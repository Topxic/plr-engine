#include "GLDevice.h"

#include "plr/shader/ShaderCompiler.h"

#include <GL/glew.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <unordered_map>

namespace plr::rhi::gl {
namespace {

uint32_t g_errorCount = 0;

/// Drains the GL error queue and logs it. Compiled out in release builds.
void checkGL([[maybe_unused]] const char* where) {
#ifndef NDEBUG
    while (GLenum e = glGetError()) {
        std::fprintf(stderr, "[plr:gl] error 0x%04x after %s\n", e, where);
        ++g_errorCount;
    }
#endif
}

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
    case Format::Depth24Plus: return {GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_FLOAT};
    case Format::Depth32Float: return {GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT};
    case Format::RGB32Float:
    case Format::Undefined: break;
    }
    throw std::runtime_error("unsupported format");
}

GLenum filter(FilterMode m) { return m == FilterMode::Nearest ? GL_NEAREST : GL_LINEAR; }
GLenum address(AddressMode m) {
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
GLenum vertexComponentType(Format f, GLint& count) {
    switch (f) {
    case Format::R32Float: count = 1; return GL_FLOAT;
    case Format::RG32Float: count = 2; return GL_FLOAT;
    case Format::RGB32Float: count = 3; return GL_FLOAT;
    case Format::RGBA32Float: count = 4; return GL_FLOAT;
    case Format::RGBA8Unorm: count = 4; return GL_UNSIGNED_BYTE;
    default: throw std::runtime_error("unsupported vertex format");
    }
}

struct GLBuffer final : Buffer {
    GLuint id = 0;
    BufferDesc d;
    explicit GLBuffer(const BufferDesc& desc) : d(desc) {
        glCreateBuffers(1, &id);
        glNamedBufferStorage(id, static_cast<GLsizeiptr>(desc.size), nullptr,
                             GL_DYNAMIC_STORAGE_BIT | GL_MAP_READ_BIT);
    }
    ~GLBuffer() override { glDeleteBuffers(1, &id); }
    uint64_t size() const override { return d.size; }
    BufferUsage usage() const override { return d.usage; }
};

struct GLTexture final : Texture {
    GLuint id = 0;
    GLenum target;
    TextureDesc d;
    explicit GLTexture(const TextureDesc& desc) : d(desc) {
        const auto fi = formatInfo(desc.format);
        target = desc.dimension == TextureDimension::D3 ? GL_TEXTURE_3D : GL_TEXTURE_2D;
        glCreateTextures(target, 1, &id);
        if (target == GL_TEXTURE_3D)
            glTextureStorage3D(id, desc.mipLevels, fi.internal, desc.width, desc.height, desc.depth);
        else
            glTextureStorage2D(id, desc.mipLevels, fi.internal, desc.width, desc.height);
        // For texel fetches without a sampler object.
        glTextureParameteri(id, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTextureParameteri(id, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }
    ~GLTexture() override { glDeleteTextures(1, &id); }
    const TextureDesc& desc() const override { return d; }
    uint64_t nativeHandle() const override { return id; }
};

struct GLSampler final : Sampler {
    GLuint id = 0;
    explicit GLSampler(const SamplerDesc& s) {
        glCreateSamplers(1, &id);
        glSamplerParameteri(id, GL_TEXTURE_MAG_FILTER, filter(s.magFilter));
        glSamplerParameteri(id, GL_TEXTURE_MIN_FILTER, filter(s.minFilter));
        glSamplerParameteri(id, GL_TEXTURE_WRAP_S, address(s.addressU));
        glSamplerParameteri(id, GL_TEXTURE_WRAP_T, address(s.addressV));
        glSamplerParameteri(id, GL_TEXTURE_WRAP_R, address(s.addressW));
    }
    ~GLSampler() override { glDeleteSamplers(1, &id); }
};

/// SPIR-V is cross-compiled to GLSL 430 up front (SPIRV-Cross), so no driver SPIR-V support
/// (GL 4.6 / ARB_gl_spirv) is needed.
struct GLShaderModule final : ShaderModule {
    ShaderStage stage_;
    std::string glsl;
    std::string label;
    std::vector<shader::SamplerPair> samplerPairs;
    explicit GLShaderModule(const ShaderModuleDesc& desc) : stage_(desc.stage), label(desc.label) {
        std::string error;
        if (!shader::spirvToGlsl430(desc.spirv, glsl, error, &samplerPairs))
            throw std::runtime_error("SPIRV-Cross failed for '" + desc.label + "': " + error);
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
    std::vector<shader::SamplerPair> samplerPairs;
    RenderPipelineDesc d;
    ~GLRenderPipeline() override {
        glDeleteProgram(program);
        glDeleteVertexArrays(1, &vao);
    }
};

struct GLComputePipeline final : ComputePipeline {
    GLuint program = 0;
    std::vector<shader::SamplerPair> samplerPairs;
    ~GLComputePipeline() override { glDeleteProgram(program); }
};

GLuint linkProgram(std::initializer_list<const ShaderModule*> modules) {
    GLuint prog = glCreateProgram();
    std::vector<GLuint> shaders;
    for (const ShaderModule* m : modules) {
        if (!m) continue;
        const auto& mod = *static_cast<const GLShaderModule*>(m);
        GLenum type = mod.stage_ == ShaderStage::Vertex     ? GL_VERTEX_SHADER
                      : mod.stage_ == ShaderStage::Fragment ? GL_FRAGMENT_SHADER
                                                            : GL_COMPUTE_SHADER;
        GLuint s = glCreateShader(type);
        const char* src = mod.glsl.c_str();
        glShaderSource(s, 1, &src, nullptr);
        glCompileShader(s);
        GLint compiled = 0;
        glGetShaderiv(s, GL_COMPILE_STATUS, &compiled);
        if (!compiled) {
            char buf[2048];
            glGetShaderInfoLog(s, sizeof buf, nullptr, buf);
            glDeleteShader(s);
            glDeleteProgram(prog);
            for (GLuint other : shaders) glDeleteShader(other);
            throw std::runtime_error("GLSL compile failed for '" + mod.label + "': " + buf);
        }
        glAttachShader(prog, s);
        shaders.push_back(s);
    }
    glLinkProgram(prog);
    checkGL("glLinkProgram");
    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    std::string log;
    if (!ok) {
        char buf[2048];
        glGetProgramInfoLog(prog, sizeof buf, nullptr, buf);
        log = buf;
    }
    for (GLuint s : shaders) glDeleteShader(s);
    if (!ok) {
        glDeleteProgram(prog);
        throw std::runtime_error("program link failed: " + log);
    }
    return prog;
}

// Sampler objects live in their own bindings (as in WGSL) but GLSL samples through combined
// samplers: remember what is bound per flat index and attach it to the paired texture unit.
GLuint g_boundSamplers[kMaxBindGroups * kMaxBindingsPerGroup] = {};
const std::vector<shader::SamplerPair>* g_currentPairs = nullptr;

void applySamplerPairs() {
    if (!g_currentPairs) return;
    for (const auto& p : *g_currentPairs)
        glBindSampler(p.textureBinding,
                      p.samplerBinding == shader::kNoSampler ? 0 : g_boundSamplers[p.samplerBinding]);
}

/// Applies a bind group using the flat `group * 16 + binding` scheme.
void applyBindGroup(uint32_t group, const GLBindGroup& bg, std::span<const uint32_t> dynOffsets) {
    size_t dyn = 0;
    for (const auto& e : bg.d.entries) {
        const BindGroupLayoutEntry* le = nullptr;
        for (const auto& l : bg.layoutEntries)
            if (l.binding == e.binding) le = &l;
        if (!le) continue;
        const GLuint index = flatBindingIndex(group, e.binding);
        switch (le->type) {
        case BindingType::UniformBuffer:
        case BindingType::StorageBuffer:
        case BindingType::ReadOnlyStorageBuffer: {
            auto* b = static_cast<GLBuffer*>(e.buffer);
            uint64_t off = e.offset;
            if (le->hasDynamicOffset && dyn < dynOffsets.size()) off += dynOffsets[dyn++];
            const uint64_t size = e.size ? e.size : b->d.size - off;
            const GLenum target = le->type == BindingType::UniformBuffer ? GL_UNIFORM_BUFFER
                                                                         : GL_SHADER_STORAGE_BUFFER;
            glBindBufferRange(target, index, b->id, static_cast<GLintptr>(off),
                              static_cast<GLsizeiptr>(size));
            break;
        }
        case BindingType::SampledTexture:
            glBindTextureUnit(index, static_cast<GLTexture*>(e.texture)->id);
            break;
        case BindingType::StorageTexture: {
            auto* t = static_cast<GLTexture*>(e.texture);
            glBindImageTexture(index, t->id, 0, GL_TRUE, 0, GL_READ_WRITE,
                               formatInfo(t->d.format).internal);
            break;
        }
        case BindingType::Sampler:
            g_boundSamplers[index] = static_cast<GLSampler*>(e.sampler)->id;
            break;
        }
    }
    applySamplerPairs();
}

struct GLComputePass final : ComputePass {
    void setPipeline(ComputePipeline& p) override {
        auto& pipeline = static_cast<GLComputePipeline&>(p);
        glUseProgram(pipeline.program);
        g_currentPairs = &pipeline.samplerPairs;
        applySamplerPairs();
    }
    void setBindGroup(uint32_t g, BindGroup& bg, std::span<const uint32_t> off) override {
        applyBindGroup(g, static_cast<GLBindGroup&>(bg), off);
    }
    void dispatch(uint32_t x, uint32_t y, uint32_t z) override {
        // Conservative default inside a compute pass (plan §5.2): barrier after every dispatch.
        glDispatchCompute(x, y, z);
        checkGL("dispatch");
        barrier();
    }
    void dispatchIndirect(Buffer& counts, uint64_t offset) override {
        glBindBuffer(GL_DISPATCH_INDIRECT_BUFFER, static_cast<GLBuffer&>(counts).id);
        glDispatchComputeIndirect(static_cast<GLintptr>(offset));
        glBindBuffer(GL_DISPATCH_INDIRECT_BUFFER, 0);
        checkGL("dispatchIndirect");
        barrier();
    }
    static void barrier() {
        glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT | GL_SHADER_IMAGE_ACCESS_BARRIER_BIT |
                        GL_TEXTURE_FETCH_BARRIER_BIT | GL_UNIFORM_BARRIER_BIT | GL_COMMAND_BARRIER_BIT);
    }
    void end() override { glUseProgram(0); }
};

struct GLRenderPass final : RenderPass {
    GLenum topo = GL_TRIANGLES;
    GLenum indexType = GL_UNSIGNED_INT;
    GLRenderPipeline* current = nullptr;
    GLuint fbo = 0;
    GLint savedViewport[4]{};

    explicit GLRenderPass(const RenderPassDesc& desc) {
        glGetIntegerv(GL_VIEWPORT, savedViewport);
        if (!desc.colorAttachments.empty() && desc.colorAttachments[0].target) {
            glCreateFramebuffers(1, &fbo);
            GLuint i = 0;
            for (const auto& c : desc.colorAttachments) {
                const auto& t = *static_cast<GLTexture*>(c.target);
                if (t.target == GL_TEXTURE_3D)
                    glNamedFramebufferTextureLayer(fbo, GL_COLOR_ATTACHMENT0 + i++, t.id, 0,
                                                   GLint(c.depthSlice));
                else
                    glNamedFramebufferTexture(fbo, GL_COLOR_ATTACHMENT0 + i++, t.id, 0);
            }
            if (desc.depth)
                glNamedFramebufferTexture(fbo, GL_DEPTH_ATTACHMENT,
                                          static_cast<GLTexture*>(desc.depth)->id, 0);
        }
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        if (fbo) {
            const auto& td = static_cast<GLTexture*>(desc.colorAttachments[0].target)->d;
            glViewport(0, 0, static_cast<GLsizei>(td.width), static_cast<GLsizei>(td.height));
        }
        GLbitfield clear = 0;
        if (!desc.colorAttachments.empty() && desc.colorAttachments[0].loadOp == LoadOp::Clear) {
            const auto& c = desc.colorAttachments[0].clearValue;
            glClearColor(c[0], c[1], c[2], c[3]);
            clear |= GL_COLOR_BUFFER_BIT;
        }
        if (desc.depthLoadOp == LoadOp::Clear) {
            glClearDepth(desc.clearDepth);
            // glClear honours the write mask, which a depthWrite = false pipeline may have left
            // off; WebGPU clears regardless of pipeline state, so match that.
            glDepthMask(GL_TRUE);
            clear |= GL_DEPTH_BUFFER_BIT;
        }
        if (clear) glClear(clear);
    }
    void setPipeline(RenderPipeline& p) override {
        current = &static_cast<GLRenderPipeline&>(p);
        glUseProgram(current->program);
        g_currentPairs = &current->samplerPairs;
        applySamplerPairs();
        glBindVertexArray(current->vao);
        topo = topology(current->d.topology);
        const auto& d = current->d;
        if (d.depthFormat != Format::Undefined) {
            glEnable(GL_DEPTH_TEST);
            glDepthMask(d.depthWrite ? GL_TRUE : GL_FALSE);
        } else {
            glDisable(GL_DEPTH_TEST);
        }
        if (d.cullBackFaces) {
            glEnable(GL_CULL_FACE);
            glCullFace(GL_BACK);
        } else {
            glDisable(GL_CULL_FACE);
        }
        if (d.blendEnabled) {
            glEnable(GL_BLEND);
            glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        } else {
            glDisable(GL_BLEND);
        }
    }
    void setBindGroup(uint32_t g, BindGroup& bg, std::span<const uint32_t> off) override {
        applyBindGroup(g, static_cast<GLBindGroup&>(bg), off);
    }
    void setVertexBuffer(uint32_t slot, Buffer& b, uint64_t offset) override {
        glVertexArrayVertexBuffer(current->vao, slot, static_cast<GLBuffer&>(b).id,
                                  static_cast<GLintptr>(offset),
                                  static_cast<GLsizei>(current->d.vertexBuffers[slot].stride));
    }
    void setIndexBuffer(Buffer& b, IndexFormat f, uint64_t) override {
        indexType = f == IndexFormat::Uint16 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT;
        glVertexArrayElementBuffer(current->vao, static_cast<GLBuffer&>(b).id);
    }
    void draw(uint32_t vc, uint32_t ic, uint32_t fv, uint32_t fi) override {
        glDrawArraysInstancedBaseInstance(topo, fv, vc, ic, fi);
        checkGL("draw");
    }
    void drawIndexed(uint32_t count, uint32_t ic, uint32_t first) override {
        const size_t sz = indexType == GL_UNSIGNED_SHORT ? 2 : 4;
        glDrawElementsInstanced(topo, count, indexType,
                                reinterpret_cast<const void*>(first * sz), ic);
        checkGL("drawIndexed");
    }
    void end() override {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        if (fbo) glDeleteFramebuffers(1, &fbo);
        fbo = 0;
        glViewport(savedViewport[0], savedViewport[1], savedViewport[2], savedViewport[3]);
    }
};

/// GL executes immediately, so the encoder only needs to hand out passes. A deferred command
/// list (replayed at submit) can replace this without touching the RHI.
struct GLCommandEncoder final : CommandEncoder {
    std::unique_ptr<ComputePass> beginComputePass() override {
        return std::make_unique<GLComputePass>();
    }
    std::unique_ptr<RenderPass> beginRenderPass(const RenderPassDesc& d) override {
        return std::make_unique<GLRenderPass>(d);
    }
    void copyBufferToBuffer(Buffer& s, uint64_t so, Buffer& d, uint64_t dof, uint64_t n) override {
        glCopyNamedBufferSubData(static_cast<GLBuffer&>(s).id, static_cast<GLBuffer&>(d).id,
                                 static_cast<GLintptr>(so), static_cast<GLintptr>(dof),
                                 static_cast<GLsizeiptr>(n));
    }
};

class GLDevice final : public Device {
public:
    GLDevice() {
        GLint v = 0;
        glGetIntegerv(GL_MAX_COMPUTE_SHADER_STORAGE_BLOCKS, &v);
        limits_.maxStorageBuffersPerShaderStage = static_cast<uint32_t>(v);
        glGetIntegerv(GL_MAX_COMPUTE_WORK_GROUP_INVOCATIONS, &v);
        limits_.maxComputeInvocationsPerWorkgroup = static_cast<uint32_t>(v);
        GLint64 v64 = 0;
        glGetInteger64v(GL_MAX_SHADER_STORAGE_BLOCK_SIZE, &v64);
        limits_.maxStorageBufferBindingSize = static_cast<uint64_t>(v64);
        glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &v);
        limits_.minUniformBufferOffsetAlignment = static_cast<uint32_t>(v);
        glGetIntegerv(GL_SHADER_STORAGE_BUFFER_OFFSET_ALIGNMENT, &v);
        limits_.minStorageBufferOffsetAlignment = static_cast<uint32_t>(v);
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &v);
        limits_.maxTextureDimension2D = static_cast<uint32_t>(v);
        glGetIntegerv(GL_MAX_3D_TEXTURE_SIZE, &v);
        limits_.maxTextureDimension3D = static_cast<uint32_t>(v);
        glGetIntegerv(GL_MAX_UNIFORM_BLOCK_SIZE, &v);
        limits_.maxUniformBufferBindingSize = static_cast<uint32_t>(v);
        features_.float32Filterable = true;
        const char* noCompute = std::getenv("PLR_NO_COMPUTE");
        features_.compute = !(noCompute && *noCompute);
    }

    Backend backend() const override { return Backend::OpenGL; }
    const Limits& limits() const override { return limits_; }
    const Features& features() const override { return features_; }
    std::string gpuName() const override {
        const auto* name = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
        return name ? name : "";
    }

    std::unique_ptr<Buffer> createBuffer(const BufferDesc& d) override {
        return std::make_unique<GLBuffer>(d);
    }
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
        p->program = linkProgram({d.vertex, d.fragment});
        for (const ShaderModule* m : {d.vertex, d.fragment})
            if (m) {
                const auto& pairs = static_cast<const GLShaderModule*>(m)->samplerPairs;
                p->samplerPairs.insert(p->samplerPairs.end(), pairs.begin(), pairs.end());
            }
        glCreateVertexArrays(1, &p->vao);
        for (uint32_t slot = 0; slot < d.vertexBuffers.size(); ++slot) {
            const auto& vb = d.vertexBuffers[slot];
            glVertexArrayBindingDivisor(p->vao, slot, vb.perInstance ? 1 : 0);
            for (const auto& a : vb.attributes) {
                GLint count = 0;
                GLenum type = vertexComponentType(a.format, count);
                glEnableVertexArrayAttrib(p->vao, a.location);
                glVertexArrayAttribFormat(p->vao, a.location, count, type,
                                          type == GL_UNSIGNED_BYTE ? GL_TRUE : GL_FALSE, a.offset);
                glVertexArrayAttribBinding(p->vao, a.location, slot);
            }
        }
        return p;
    }
    std::unique_ptr<ComputePipeline> createComputePipeline(const ComputePipelineDesc& d) override {
        auto p = std::make_unique<GLComputePipeline>();
        p->program = linkProgram({d.compute});
        p->samplerPairs = static_cast<const GLShaderModule*>(d.compute)->samplerPairs;
        return p;
    }

    std::unique_ptr<CommandEncoder> createCommandEncoder() override {
        return std::make_unique<GLCommandEncoder>();
    }
    void submit(CommandEncoder&) override {
        glFlush();
        checkGL("submit");
    }

    void writeBuffer(Buffer& b, uint64_t offset, std::span<const std::byte> data) override {
        glNamedBufferSubData(static_cast<GLBuffer&>(b).id, static_cast<GLintptr>(offset),
                             static_cast<GLsizeiptr>(data.size()), data.data());
    }
    void writeTexture(Texture& t, std::span<const std::byte> data) override {
        auto& gt = static_cast<GLTexture&>(t);
        const auto fi = formatInfo(gt.d.format);
        if (gt.target == GL_TEXTURE_3D)
            glTextureSubImage3D(gt.id, 0, 0, 0, 0, gt.d.width, gt.d.height, gt.d.depth, fi.format,
                                fi.type, data.data());
        else
            glTextureSubImage2D(gt.id, 0, 0, 0, gt.d.width, gt.d.height, fi.format, fi.type,
                                data.data());
    }

    // GL could read back synchronously, but the RHI contract is async. The result is queued and
    // delivered from poll() so app code behaves identically on WebGPU.
    void readBufferAsync(Buffer& b, uint64_t offset, uint64_t size, ReadbackCallback cb) override {
        std::vector<std::byte> bytes(size);
        glGetNamedBufferSubData(static_cast<GLBuffer&>(b).id, static_cast<GLintptr>(offset),
                                static_cast<GLsizeiptr>(size), bytes.data());
        pending_.push_back({std::move(bytes), std::move(cb)});
    }
    void readTextureAsync(Texture& t, ReadbackCallback cb) override {
        auto& gt = static_cast<GLTexture&>(t);
        const auto fi = formatInfo(gt.d.format);
        std::vector<std::byte> bytes(size_t(gt.d.width) * gt.d.height * bytesPerTexel(gt.d.format));
        glGetTextureImage(gt.id, 0, fi.format, fi.type, static_cast<GLsizei>(bytes.size()),
                          bytes.data());
        checkGL("readTextureAsync");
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

uint32_t errorCount() { return g_errorCount; }

std::unique_ptr<Device> createDevice() { return std::make_unique<GLDevice>(); }

} // namespace plr::rhi::gl
