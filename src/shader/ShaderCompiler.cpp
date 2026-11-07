#include "plr/shader/ShaderCompiler.h"

#include <glslang/Public/ResourceLimits.h>
#include <glslang/Public/ShaderLang.h>
#include <glslang/SPIRV/GlslangToSpv.h>
#include <spirv_cross/spirv_glsl.hpp>

#include <fstream>
#include <mutex>
#include <set>
#include <sstream>

namespace plr::shader {
namespace fs = std::filesystem;

namespace {

void initGlslang() {
    static std::once_flag once;
    std::call_once(once, [] { glslang::InitializeProcess(); });
}

std::string readFile(const fs::path& p, bool& ok) {
    std::ifstream f(p, std::ios::binary);
    ok = f.good();
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

EShLanguage toGlslang(rhi::ShaderStage s) {
    switch (s) {
    case rhi::ShaderStage::Vertex: return EShLangVertex;
    case rhi::ShaderStage::Fragment: return EShLangFragment;
    default: return EShLangCompute;
    }
}

class Includer final : public glslang::TShader::Includer {
public:
    Includer(const std::vector<fs::path>& dirs, std::vector<fs::path>& deps)
        : dirs_(dirs), deps_(deps) {}

    IncludeResult* includeLocal(const char* header, const char* includer, size_t) override {
        std::vector<fs::path> candidates;
        const fs::path base = fs::path(includer).parent_path();
        candidates.push_back(base / header);
        for (const auto& d : dirs_) candidates.push_back(d / header);
        return open(header, candidates);
    }
    IncludeResult* includeSystem(const char* header, const char* includer, size_t depth) override {
        return includeLocal(header, includer, depth);
    }
    void releaseInclude(IncludeResult* r) override {
        if (!r) return;
        delete static_cast<std::string*>(r->userData);
        delete r;
    }

private:
    IncludeResult* open(const char* header, const std::vector<fs::path>& candidates) {
        for (const auto& c : candidates) {
            // Include-once: a file already pulled into this compile (e.g. via two headers that
            // both include it) is replaced by an empty result, so its declarations are not
            // pasted twice and redefined.
            std::error_code ec;
            fs::path key = fs::weakly_canonical(c, ec);
            if (ec) key = c.lexically_normal();
            if (fs::exists(c, ec) && seen_.count(key)) {
                auto* empty = new std::string();
                return new IncludeResult(c.string(), empty->data(), 0, empty);
            }
            bool ok = false;
            auto* content = new std::string(readFile(c, ok));
            if (!ok) {
                delete content;
                continue;
            }
            seen_.insert(key);
            deps_.push_back(c);
            // The result is named by its path so diagnostics point at the right file.
            return new IncludeResult(c.string(), content->data(), content->size(), content);
        }
        (void)header;
        return nullptr;
    }
    const std::vector<fs::path>& dirs_;
    std::vector<fs::path>& deps_;
    std::set<fs::path> seen_;
};

} // namespace

CompileResult compileGlsl(rhi::ShaderStage stage, std::string_view source, const std::string& name,
                          const std::vector<fs::path>& includeDirs) {
    initGlslang();
    CompileResult result;
    result.dependencies.push_back(name);

    const EShLanguage lang = toGlslang(stage);
    glslang::TShader shader(lang);
    const std::string text(source);
    const char* str = text.c_str();
    const int len = static_cast<int>(text.size());
    const char* names = name.c_str();
    shader.setStringsWithLengthsAndNames(&str, &len, &names, 1);
    shader.setEnvInput(glslang::EShSourceGlsl, lang, glslang::EShClientVulkan, 100);
    shader.setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_1);
    shader.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_3);

    Includer includer(includeDirs, result.dependencies);
    const auto messages = static_cast<EShMessages>(EShMsgSpvRules | EShMsgVulkanRules);
    if (!shader.parse(GetDefaultResources(), 450, false, messages, includer)) {
        result.log = std::string(shader.getInfoLog()) + shader.getInfoDebugLog();
        return result;
    }
    glslang::TProgram program;
    program.addShader(&shader);
    if (!program.link(messages)) {
        result.log = std::string(program.getInfoLog()) + program.getInfoDebugLog();
        return result;
    }
    glslang::GlslangToSpv(*program.getIntermediate(lang), result.spirv);
    result.log = shader.getInfoLog();
    result.ok = !result.spirv.empty();
    return result;
}

CompileResult compileGlslFile(const fs::path& path, const std::vector<fs::path>& includeDirs) {
    bool ok = false;
    const std::string src = readFile(path, ok);
    if (!ok) {
        CompileResult r;
        r.log = "cannot open shader file " + path.string();
        r.dependencies.push_back(path);
        return r;
    }
    const std::string ext = path.extension().string();
    rhi::ShaderStage stage = ext == ".vert"   ? rhi::ShaderStage::Vertex
                             : ext == ".frag" ? rhi::ShaderStage::Fragment
                                              : rhi::ShaderStage::Compute;
    auto r = compileGlsl(stage, src, path.string(), includeDirs);
    if (r.dependencies.empty() || r.dependencies.front() != path) r.dependencies.push_back(path);
    return r;
}

bool spirvToGlsl430(const std::vector<uint32_t>& spirv, std::string& glsl, std::string& error,
                    std::vector<SamplerPair>* samplerPairs) {
    try {
        spirv_cross::CompilerGLSL compiler(spirv);
        spirv_cross::CompilerGLSL::Options opts;
        opts.version = 430;
        opts.es = false;
        opts.vulkan_semantics = false;
        opts.separate_shader_objects = false;
        compiler.set_common_options(opts);

        auto res = compiler.get_shader_resources();
        auto remap = [&](const spirv_cross::SmallVector<spirv_cross::Resource>& list) {
            for (const auto& r : list) {
                const uint32_t set = compiler.get_decoration(r.id, spv::DecorationDescriptorSet);
                const uint32_t binding = compiler.get_decoration(r.id, spv::DecorationBinding);
                compiler.set_decoration(r.id, spv::DecorationBinding,
                                        rhi::flatBindingIndex(set, binding));
                compiler.unset_decoration(r.id, spv::DecorationDescriptorSet);
            }
        };
        remap(res.uniform_buffers);
        remap(res.storage_buffers);
        remap(res.sampled_images);
        remap(res.separate_images);
        remap(res.separate_samplers);
        remap(res.storage_images);

        // Separate textures and samplers (needed for WGSL) become combined samplers again.
        // Each combined sampler takes the texture's binding, which is its texture unit.
        auto flatOf = [&](spirv_cross::ID id) {
            return compiler.get_decoration(id, spv::DecorationBinding);
        };
        compiler.build_combined_image_samplers();
        for (const auto& c : compiler.get_combined_image_samplers()) {
            const uint32_t textureBinding = flatOf(c.image_id);
            compiler.set_decoration(c.combined_id, spv::DecorationBinding, textureBinding);
            if (samplerPairs) samplerPairs->push_back({textureBinding, flatOf(c.sampler_id)});
        }
        glsl = compiler.compile();
        return true;
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
}

bool reflectBlocks(const std::vector<uint32_t>& spirv, std::vector<BlockInfo>& blocks,
                   std::string& error) {
    try {
        spirv_cross::Compiler compiler(spirv);
        auto res = compiler.get_shader_resources();
        auto collect = [&](const spirv_cross::SmallVector<spirv_cross::Resource>& list,
                           bool isUniform) {
            for (const auto& r : list) {
                BlockInfo b;
                b.name = r.name;
                b.isUniform = isUniform;
                b.set = compiler.get_decoration(r.id, spv::DecorationDescriptorSet);
                b.binding = compiler.get_decoration(r.id, spv::DecorationBinding);
                const auto& type = compiler.get_type(r.base_type_id);
                b.size = static_cast<uint32_t>(compiler.get_declared_struct_size(type));
                for (uint32_t i = 0; i < type.member_types.size(); ++i) {
                    BlockMember m;
                    m.name = compiler.get_member_name(r.base_type_id, i);
                    m.offset = compiler.type_struct_member_offset(type, i);
                    m.size = static_cast<uint32_t>(compiler.get_declared_struct_member_size(type, i));
                    b.members.push_back(std::move(m));
                }
                blocks.push_back(std::move(b));
            }
        };
        collect(res.uniform_buffers, true);
        collect(res.storage_buffers, false);
        return true;
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
}

} // namespace plr::shader
