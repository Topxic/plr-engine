#include "WebGL2Device.h"

#include "plr/shader/ShaderCompiler.h" // kNoSampler

#include <emscripten/html5_webgl.h>
#include <GLES3/gl3.h>
#include <webgl/webgl2.h> // glGetBufferSubData, which OpenGL ES lacks

#include <cstdio>
#include <algorithm>
#include <stdexcept>
#include <string>

namespace plr::rhi::webgl {
namespace {

constexpr GLenum GL_UNMASKED_RENDERER_WEBGL = 0x9246; // of WEBGL_debug_renderer_info

struct FormatInfo {
    GLenum internal, format, type;
};

FormatInfo formatInfo(Format f) {
    switch (f) {
    case Format::R8Unorm: return {GL_R8, GL_RED, GL_UNSIGNED_BYTE};
    case Format::RG8Unorm: return {GL_RG8, GL_RG, GL_UNSIGNED_BYTE};
    case Format::RGBA8Unorm:
    case Format::BGRA8Unorm: return {GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE};
    case Format::RGBA8UnormSrgb: return {GL_SRGB8_ALPHA8, GL_RGBA, GL_UNSIGNED_BYTE};
    case Format::R16Float: return {GL_R16F, GL_RED, GL_HALF_FLOAT};
    case Format::RGBA16Float: return {GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT};
    case Format::R32Float: return {GL_R32F, GL_RED, GL_FLOAT};
    case Format::RG32Float: return {GL_RG32F, GL_RG, GL_FLOAT};
    case Format::RGBA32Float: return {GL_RGBA32F, GL_RGBA, GL_FLOAT};
    case Format::Depth24Plus: return {GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT};
    case Format::Depth32Float: return {GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT};
    case Format::RGB32Float:
    case Format::Undefined: break;
    }
    throw std::runtime_error("unsupported format");
}

GLint filter(FilterMode m) { return m == FilterMode::Nearest ? GL_NEAREST : GL_LINEAR; }
GLint address(AddressMode m) {
    switch (m) {
    case AddressMode::Repeat: return GL_REPEAT;
    case AddressMode::MirrorRepeat: return GL_MIRRORED_REPEAT;
    default: return GL_CLAMP_TO_EDGE;
    }
}
GLenum topology(PrimitiveTopology t) {
    switch (t) {
    case PrimitiveTopology::TriangleStrip: return GL_TRIANGLE_STRIP;
    case PrimitiveTopology::LineList: return GL_LINES;
    case PrimitiveTopology::PointList: return GL_POINTS;
    default: return GL_TRIANGLES;
    }
}

[[noreturn]] void noCompute(const char* what) {
    throw std::runtime_error(std::string("WebGL 2 has no ") + what + "; check Features::compute");
}

struct GLBuffer final : Buffer {
    GLuint id = 0;
    GLenum target; // WebGL never lets an index buffer be bound as anything else
    BufferDesc d;
    explicit GLBuffer(const BufferDesc& desc)
        : target(any(desc.usage & BufferUsage::Index)     ? GL_ELEMENT_ARRAY_BUFFER
                 : any(desc.usage & BufferUsage::Uniform) ? GL_UNIFORM_BUFFER
                                                          : GL_ARRAY_BUFFER),
          d(desc) {
        if (any(desc.usage & BufferUsage::Storage)) noCompute("storage buffers");
        glGenBuffers(1, &id);
        glBindVertexArray(0); // an index buffer would otherwise attach to it
        glBindBuffer(target, id);
        glBufferData(target, static_cast<GLsizeiptr>(desc.size), nullptr, GL_DYNAMIC_DRAW);
    }
    ~GLBuffer() override { glDeleteBuffers(1, &id); }
    uint64_t size() const override { return d.size; }
    BufferUsage usage() const override { return d.usage; }
};

struct GLTexture final : Texture {
    GLuint id = 0;
    GLenum target;
    TextureDesc d;
    explicit GLTexture(const TextureDesc& desc)
        : target(desc.dimension == TextureDimension::D3 ? GL_TEXTURE_3D : GL_TEXTURE_2D), d(desc) {
        if (any(desc.usage & TextureUsage::Storage)) noCompute("storage textures");
        const auto fi = formatInfo(desc.format);
        glGenTextures(1, &id);
        bind();
        const auto w = GLsizei(desc.width), h = GLsizei(desc.height);
        if (target == GL_TEXTURE_3D)
            glTexStorage3D(target, GLsizei(desc.mipLevels), fi.internal, w, h, GLsizei(desc.depth));
        else
            glTexStorage2D(target, GLsizei(desc.mipLevels), fi.internal, w, h);
        // For texel fetches without a sampler object: 32-bit floats may only be read like this.
        glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }
    ~GLTexture() override { glDeleteTextures(1, &id); }
    void bind() const {
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(target, id);
    }
    const TextureDesc& desc() const override { return d; }
    uint64_t nativeHandle() const override { return id; }
};

struct GLSampler final : Sampler {
    GLuint id = 0;
    explicit GLSampler(const SamplerDesc& s) {
        glGenSamplers(1, &id);
        glSamplerParameteri(id, GL_TEXTURE_MAG_FILTER, filter(s.magFilter));
        glSamplerParameteri(id, GL_TEXTURE_MIN_FILTER, filter(s.minFilter));
        glSamplerParameteri(id, GL_TEXTURE_WRAP_S, address(s.addressU));
        glSamplerParameteri(id, GL_TEXTURE_WRAP_T, address(s.addressV));
        glSamplerParameteri(id, GL_TEXTURE_WRAP_R, address(s.addressW));
    }
    ~GLSampler() override { glDeleteSamplers(1, &id); }
};

struct GLShaderModule final : ShaderModule {
    ShaderStage stage_;
    std::string source, label;
    explicit GLShaderModule(const ShaderModuleDesc& d) : stage_(d.stage), source(d.glslEs), label(d.label) {
        if (stage_ == ShaderStage::Compute) noCompute("compute shaders");
        if (source.empty())
            throw std::runtime_error("'" + label + "' uses something WebGL 2 lacks, such as a storage buffer");
    }
    ShaderStage stage() const override { return stage_; }
};

struct GLBindGroupLayout final : BindGroupLayout {
    BindGroupLayoutDesc d;
};

struct GLBindGroup final : BindGroup {
    BindGroupDesc d;
    std::vector<BindGroupLayoutEntry> layoutEntries;
};

struct GLRenderPipeline final : RenderPipeline {
    GLuint program = 0, vao = 0;
    RenderPipelineDesc d;
    /// What the program reads, by flat binding index. The position in the list is the uniform
    /// buffer binding point or texture unit, of which there are too few for the flat indices.
    std::vector<uint32_t> uniformBlocks;
    std::vector<shader::SamplerPair> textures;
    ~GLRenderPipeline() override {
        glDeleteProgram(program);
        glDeleteVertexArrays(1, &vao);
    }
};

GLuint compile(const GLShaderModule& m) {
    const GLuint s = glCreateShader(m.stage_ == ShaderStage::Vertex ? GL_VERTEX_SHADER : GL_FRAGMENT_SHADER);
    const char* src = m.source.c_str();
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    return s;
}

/// Status is only asked for after linking, so the browser can compile both stages in parallel.
GLuint link(const GLShaderModule& vertex, const GLShaderModule& fragment) {
    const GLuint program = glCreateProgram();
    const GLuint shaders[] = {compile(vertex), compile(fragment)};
    for (GLuint s : shaders) glAttachShader(program, s);
    glLinkProgram(program);
    GLint ok = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    std::string log;
    if (!ok) {
        char buf[2048];
        for (int i = 0; i < 2; ++i) {
            glGetShaderInfoLog(shaders[i], sizeof buf, nullptr, buf);
            if (buf[0]) log += "\n" + (i ? fragment : vertex).label + ": " + buf;
        }
        glGetProgramInfoLog(program, sizeof buf, nullptr, buf);
        log += std::string("\n") + buf;
    }
    for (GLuint s : shaders) glDeleteShader(s);
    if (!ok) {
        glDeleteProgram(program);
        throw std::runtime_error("shader program failed: " + log);
    }
    return program;
}

/// Reads the bindings back from the names spirvToGlslEs300 gave to blocks and samplers.
void assignBindings(GLRenderPipeline& p) {
    glUseProgram(p.program);
    GLint count = 0;
    char name[128];
    glGetProgramiv(p.program, GL_ACTIVE_UNIFORM_BLOCKS, &count);
    for (GLint i = 0; i < count; ++i) {
        glGetActiveUniformBlockName(p.program, GLuint(i), sizeof name, nullptr, name);
        unsigned flat = 0;
        if (std::sscanf(name, "plr_ub_%u", &flat) != 1) continue;
        glUniformBlockBinding(p.program, GLuint(i), GLuint(p.uniformBlocks.size()));
        p.uniformBlocks.push_back(flat);
    }
    glGetProgramiv(p.program, GL_ACTIVE_UNIFORMS, &count);
    for (GLint i = 0; i < count; ++i) {
        GLint size = 0;
        GLenum type = 0;
        glGetActiveUniform(p.program, GLuint(i), sizeof name, nullptr, &size, &type, name);
        unsigned texture = 0, sampler = 0;
        const int read = std::sscanf(name, "plr_tex_%u_%u", &texture, &sampler);
        if (read < 1) continue;
        glUniform1i(glGetUniformLocation(p.program, name), GLint(p.textures.size()));
        p.textures.push_back({texture, read == 2 ? sampler : shader::kNoSampler});
    }
}

/// What the bind groups of the current pass hold, by flat binding index.
struct Bindings {
    static constexpr uint32_t kCount = kMaxBindGroups * kMaxBindingsPerGroup;
    struct Range {
        GLuint buffer = 0;
        GLintptr offset = 0;
        GLsizeiptr size = 0;
    };
    Range uniforms[kCount];
    const GLTexture* textures[kCount] = {};
    GLuint samplers[kCount] = {};

    void set(uint32_t group, const GLBindGroup& bg, std::span<const uint32_t> dynamicOffsets) {
        size_t dynamic = 0;
        for (const auto& e : bg.d.entries) {
            const uint32_t index = flatBindingIndex(group, e.binding);
            if (e.texture) textures[index] = static_cast<const GLTexture*>(e.texture);
            if (e.sampler) samplers[index] = static_cast<const GLSampler*>(e.sampler)->id;
            if (!e.buffer) continue;
            uint64_t offset = e.offset;
            for (const auto& l : bg.layoutEntries)
                if (l.binding == e.binding && l.hasDynamicOffset && dynamic < dynamicOffsets.size())
                    offset += dynamicOffsets[dynamic++];
            const auto& b = *static_cast<const GLBuffer*>(e.buffer);
            uniforms[index] = {b.id, GLintptr(offset), GLsizeiptr(e.size ? e.size : b.d.size - offset)};
        }
    }

    void apply(const GLRenderPipeline& p) const {
        for (GLuint i = 0; i < p.uniformBlocks.size(); ++i) {
            const Range& r = uniforms[p.uniformBlocks[i]];
            glBindBufferRange(GL_UNIFORM_BUFFER, i, r.buffer, r.offset, r.size);
        }
        for (GLuint i = 0; i < p.textures.size(); ++i) {
            const auto& pair = p.textures[i];
            const GLTexture* t = textures[pair.textureBinding];
            if (!t) throw std::runtime_error("no texture bound at " + std::to_string(pair.textureBinding));
            glActiveTexture(GL_TEXTURE0 + i);
            glBindTexture(t->target, t->id);
            glBindSampler(i, pair.samplerBinding == shader::kNoSampler ? 0 : samplers[pair.samplerBinding]);
        }
    }
    /// The code around the device (ImGui, uploads) expects no sampler objects.
    static void leave(const GLRenderPipeline& p) {
        for (GLuint i = 0; i < p.textures.size(); ++i) glBindSampler(i, 0);
    }
};

struct GLRenderPass final : RenderPass {
    GLRenderPipeline* current = nullptr;
    Bindings bindings;
    GLuint fbo = 0;
    GLenum indexType = GL_UNSIGNED_INT;
    uint64_t indexOffset = 0;
    GLint savedViewport[4]{};

    explicit GLRenderPass(const RenderPassDesc& desc) {
        glGetIntegerv(GL_VIEWPORT, savedViewport);
        const auto& colors = desc.colorAttachments;
        if (!colors.empty() && colors[0].target) {
            glGenFramebuffers(1, &fbo);
            glBindFramebuffer(GL_FRAMEBUFFER, fbo);
            std::vector<GLenum> buffers;
            for (const auto& c : colors) {
                const auto& t = *static_cast<GLTexture*>(c.target);
                const GLenum slot = GL_COLOR_ATTACHMENT0 + GLenum(buffers.size());
                if (t.target == GL_TEXTURE_3D)
                    glFramebufferTextureLayer(GL_FRAMEBUFFER, slot, t.id, 0, GLint(c.depthSlice));
                else
                    glFramebufferTexture2D(GL_FRAMEBUFFER, slot, GL_TEXTURE_2D, t.id, 0);
                buffers.push_back(slot);
            }
            glDrawBuffers(GLsizei(buffers.size()), buffers.data());
            if (desc.depth)
                glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D,
                                       static_cast<GLTexture*>(desc.depth)->id, 0);
            const auto& d = colors[0].target->desc();
            glViewport(0, 0, GLsizei(d.width), GLsizei(d.height));
        } else {
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
        }
        // Clears honour these; WebGPU's do not depend on earlier pipelines.
        glDisable(GL_SCISSOR_TEST);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glDepthMask(GL_TRUE);
        for (GLint i = 0; i < GLint(colors.size()); ++i)
            if (colors[size_t(i)].loadOp == LoadOp::Clear)
                glClearBufferfv(GL_COLOR, i, colors[size_t(i)].clearValue.data());
        if (desc.depth && desc.depthLoadOp == LoadOp::Clear) glClearBufferfv(GL_DEPTH, 0, &desc.clearDepth);
    }

    void setPipeline(RenderPipeline& p) override {
        current = &static_cast<GLRenderPipeline&>(p);
        const auto& d = current->d;
        glUseProgram(current->program);
        glBindVertexArray(current->vao);
        auto enable = [](GLenum what, bool on) { on ? glEnable(what) : glDisable(what); };
        enable(GL_DEPTH_TEST, d.depthFormat != Format::Undefined);
        glDepthMask(d.depthWrite ? GL_TRUE : GL_FALSE);
        glDepthFunc(GL_LESS);
        enable(GL_CULL_FACE, d.cullBackFaces);
        enable(GL_BLEND, d.blendEnabled);
        glBlendEquation(GL_FUNC_ADD);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    }
    void setBindGroup(uint32_t g, BindGroup& bg, std::span<const uint32_t> offsets) override {
        bindings.set(g, static_cast<GLBindGroup&>(bg), offsets);
    }
    void setVertexBuffer(uint32_t slot, Buffer& b, uint64_t offset) override {
        const auto& layout = current->d.vertexBuffers[slot];
        glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLBuffer&>(b).id);
        for (const auto& a : layout.attributes) {
            const bool bytes = a.format == Format::RGBA8Unorm;
            const GLint count = bytes ? 4 : GLint(bytesPerTexel(a.format) / 4);
            glEnableVertexAttribArray(a.location);
            glVertexAttribPointer(a.location, count, bytes ? GL_UNSIGNED_BYTE : GL_FLOAT,
                                  bytes ? GL_TRUE : GL_FALSE, GLsizei(layout.stride),
                                  reinterpret_cast<const void*>(uintptr_t(offset + a.offset)));
            glVertexAttribDivisor(a.location, layout.perInstance ? 1 : 0);
        }
    }
    void setIndexBuffer(Buffer& b, IndexFormat f, uint64_t offset) override {
        indexType = f == IndexFormat::Uint16 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT;
        indexOffset = offset;
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLBuffer&>(b).id);
    }
    void draw(uint32_t vc, uint32_t ic, uint32_t fv, uint32_t firstInstance) override {
        if (firstInstance) throw std::runtime_error("WebGL 2 cannot draw from a first instance");
        bindings.apply(*current);
        glDrawArraysInstanced(topology(current->d.topology), GLint(fv), GLsizei(vc), GLsizei(ic));
        Bindings::leave(*current);
    }
    void drawIndexed(uint32_t count, uint32_t ic, uint32_t first) override {
        bindings.apply(*current);
        const uint64_t at = indexOffset + uint64_t(first) * (indexType == GL_UNSIGNED_SHORT ? 2 : 4);
        glDrawElementsInstanced(topology(current->d.topology), GLsizei(count), indexType,
                                reinterpret_cast<const void*>(uintptr_t(at)), GLsizei(ic));
        Bindings::leave(*current);
    }
    void end() override {
        glBindVertexArray(0);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        if (fbo) glDeleteFramebuffers(1, &fbo);
        fbo = 0;
        glViewport(savedViewport[0], savedViewport[1], savedViewport[2], savedViewport[3]);
    }
};

struct GLCommandEncoder final : CommandEncoder {
    std::unique_ptr<ComputePass> beginComputePass() override { noCompute("compute passes"); }
    std::unique_ptr<RenderPass> beginRenderPass(const RenderPassDesc& d) override {
        return std::make_unique<GLRenderPass>(d);
    }
    void copyBufferToBuffer(Buffer& s, uint64_t so, Buffer& d, uint64_t dof, uint64_t n) override {
        glBindBuffer(GL_COPY_READ_BUFFER, static_cast<GLBuffer&>(s).id);
        glBindBuffer(GL_COPY_WRITE_BUFFER, static_cast<GLBuffer&>(d).id);
        glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, GLintptr(so), GLintptr(dof),
                            GLsizeiptr(n));
    }
};

class WebGL2Device final : public Device {
public:
    explicit WebGL2Device(bool float32Filterable) {
        auto get = [](GLenum what) {
            GLint v = 0;
            glGetIntegerv(what, &v);
            return uint32_t(v);
        };
        limits_.maxStorageBuffersPerShaderStage = 0;
        limits_.maxStorageBufferBindingSize = 0;
        limits_.maxComputeInvocationsPerWorkgroup = 0;
        limits_.maxComputeWorkgroupSizeX = limits_.maxComputeWorkgroupSizeY = 0;
        limits_.maxComputeWorkgroupSizeZ = 0;
        limits_.minUniformBufferOffsetAlignment = get(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT);
        limits_.maxUniformBufferBindingSize = get(GL_MAX_UNIFORM_BLOCK_SIZE);
        limits_.maxTextureDimension2D = get(GL_MAX_TEXTURE_SIZE);
        limits_.maxTextureDimension3D = get(GL_MAX_3D_TEXTURE_SIZE);
        features_.float32Filterable = float32Filterable;
        features_.compute = false;
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
    }

    Backend backend() const override { return Backend::WebGL2; }
    const Limits& limits() const override { return limits_; }
    const Features& features() const override { return features_; }
    std::string gpuName() const override {
        // Firefox gives the name as GL_RENDERER; elsewhere that is only "WebKit WebGL".
        const bool unmasked = emscripten_webgl_enable_extension(emscripten_webgl_get_current_context(),
                                                                "WEBGL_debug_renderer_info");
        const auto* name = reinterpret_cast<const char*>(
            glGetString(unmasked ? GL_UNMASKED_RENDERER_WEBGL : GL_RENDERER));
        return name ? name : "";
    }

    std::unique_ptr<Buffer> createBuffer(const BufferDesc& d) override { return std::make_unique<GLBuffer>(d); }
    std::unique_ptr<Texture> createTexture(const TextureDesc& d) override {
        return std::make_unique<GLTexture>(d);
    }
    std::unique_ptr<Sampler> createSampler(const SamplerDesc& d) override {
        return std::make_unique<GLSampler>(d);
    }
    std::unique_ptr<ShaderModule> createShaderModule(const ShaderModuleDesc& d) override {
        return std::make_unique<GLShaderModule>(d);
    }
    std::unique_ptr<BindGroupLayout> createBindGroupLayout(const BindGroupLayoutDesc& d) override {
        auto l = std::make_unique<GLBindGroupLayout>();
        l->d = d;
        return l;
    }
    std::unique_ptr<BindGroup> createBindGroup(const BindGroupDesc& d) override {
        auto bg = std::make_unique<GLBindGroup>();
        bg->d = d;
        bg->layoutEntries = static_cast<GLBindGroupLayout*>(d.layout)->d.entries;
        return bg;
    }
    std::unique_ptr<RenderPipeline> createRenderPipeline(const RenderPipelineDesc& d) override {
        auto p = std::make_unique<GLRenderPipeline>();
        p->d = d;
        p->program = link(static_cast<const GLShaderModule&>(*d.vertex),
                          static_cast<const GLShaderModule&>(*d.fragment));
        assignBindings(*p);
        glGenVertexArrays(1, &p->vao);
        return p;
    }
    std::unique_ptr<ComputePipeline> createComputePipeline(const ComputePipelineDesc&) override {
        noCompute("compute pipelines");
    }

    std::unique_ptr<CommandEncoder> createCommandEncoder() override {
        return std::make_unique<GLCommandEncoder>();
    }
    void submit(CommandEncoder&) override {} // passes run while they are recorded

    void writeBuffer(Buffer& buffer, uint64_t offset, std::span<const std::byte> data) override {
        auto& b = static_cast<GLBuffer&>(buffer);
        glBindVertexArray(0);
        glBindBuffer(b.target, b.id);
        glBufferSubData(b.target, GLintptr(offset), GLsizeiptr(data.size()), data.data());
    }
    void writeTexture(Texture& texture, std::span<const std::byte> data) override {
        auto& t = static_cast<GLTexture&>(texture);
        const auto fi = formatInfo(t.d.format);
        t.bind();
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        const auto w = GLsizei(t.d.width), h = GLsizei(t.d.height);
        if (t.target == GL_TEXTURE_3D)
            glTexSubImage3D(t.target, 0, 0, 0, 0, w, h, GLsizei(t.d.depth), fi.format, fi.type, data.data());
        else
            glTexSubImage2D(t.target, 0, 0, 0, w, h, fi.format, fi.type, data.data());
    }

    void readBufferAsync(Buffer& buffer, uint64_t offset, uint64_t size, ReadbackCallback cb) override {
        auto& b = static_cast<GLBuffer&>(buffer);
        std::vector<std::byte> bytes(size);
        glBindVertexArray(0);
        glBindBuffer(b.target, b.id);
        emscripten_glGetBufferSubData(b.target, GLintptr(offset), GLsizeiptr(size), bytes.data());
        pending_.push_back({std::move(bytes), std::move(cb)});
    }
    /// 8-bit and float formats with four channels only, which every context can read.
    void readTextureAsync(Texture& texture, ReadbackCallback cb) override {
        auto& t = static_cast<GLTexture&>(texture);
        const auto fi = formatInfo(t.d.format);
        if (fi.format != GL_RGBA) throw std::runtime_error("readTextureAsync: needs an RGBA format");
        std::vector<std::byte> bytes(size_t(t.d.width) * t.d.height * bytesPerTexel(t.d.format));
        GLuint fbo = 0;
        glGenFramebuffers(1, &fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t.id, 0);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, GLsizei(t.d.width), GLsizei(t.d.height), fi.format, fi.type, bytes.data());
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteFramebuffers(1, &fbo);
        pending_.push_back({std::move(bytes), std::move(cb)});
    }
    void poll() override {
        auto ready = std::move(pending_);
        pending_.clear();
        for (auto& r : ready) r.cb(r.bytes);
    }

private:
    struct Readback {
        std::vector<std::byte> bytes;
        ReadbackCallback cb;
    };
    Limits limits_;
    Features features_;
    std::vector<Readback> pending_;
};

} // namespace

std::unique_ptr<Device> createDevice(bool float32Filterable) {
    return std::make_unique<WebGL2Device>(float32Filterable);
}

} // namespace plr::rhi::webgl
