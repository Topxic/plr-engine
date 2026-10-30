#include "darling/shader/ReloadableShader.h"

#include "darling/shader/Reflection.h"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace darling::shader {

ReloadableShader::ReloadableShader(rhi::Device& device, std::filesystem::path path,
                                   std::vector<std::filesystem::path> includeDirs)
    : device_(device), path_(std::move(path)), includeDirs_(std::move(includeDirs)) {
    if (!compile(true)) throw std::runtime_error(lastError_);
}

bool ReloadableShader::reload() {
    const bool ok = compile(false);
    if (!ok) std::fprintf(stderr, "[darling:shader] reload failed, keeping previous version\n%s\n",
                          lastError_.c_str());
    return ok;
}

namespace {
rhi::ShaderStage stageFromExtension(const std::filesystem::path& path) {
    return path.extension() == ".vert"   ? rhi::ShaderStage::Vertex
           : path.extension() == ".frag" ? rhi::ShaderStage::Fragment
                                         : rhi::ShaderStage::Compute;
}
} // namespace

#ifdef __EMSCRIPTEN__

// Web: no shader compiler ships to the browser. The build (darling-shaderc + Naga) produced
// <shader>.wgsl and <shader>.json next to the preloaded files; hot reload is unavailable.
bool ReloadableShader::compile(bool) {
    auto read = [](const std::filesystem::path& p, std::string& out) {
        std::ifstream f(p, std::ios::binary);
        if (!f) return false;
        std::stringstream ss;
        ss << f.rdbuf();
        out = ss.str();
        return true;
    };
    std::string wgsl, json;
    const std::filesystem::path wgslPath = path_.string() + ".wgsl", jsonPath = path_.string() + ".json";
    if (!read(wgslPath, wgsl) || !read(jsonPath, json)) {
        lastError_ = "missing precompiled shader " + wgslPath.string();
        return false;
    }
    std::vector<BlockInfo> blocks;
    std::string error;
    if (!blocksFromJson(json, blocks, error)) {
        lastError_ = "bad reflection data for " + path_.string() + ": " + error;
        return false;
    }
    rhi::ShaderModuleDesc desc;
    desc.wgsl = std::move(wgsl);
    desc.label = path_.string();
    desc.stage = stageFromExtension(path_);
    try {
        module_ = device_.createShaderModule(desc);
    } catch (const std::exception& e) {
        lastError_ = e.what();
        return false;
    }
    blocks_ = std::move(blocks);
    lastError_.clear();
    ++version_;
    return true;
}

#else

bool ReloadableShader::compile(bool first) {
    auto result = compileGlslFile(path_, includeDirs_);
    // Track even on failure so that fixing the file (or its include) triggers the next reload.
    watcher_.track(result.dependencies);
    if (!result.ok) {
        lastError_ = result.log;
        return false;
    }

    std::vector<BlockInfo> blocks;
    std::string error;
    if (!reflectBlocks(result.spirv, blocks, error)) {
        lastError_ = "reflection failed: " + error;
        return false;
    }
    // A changed block layout is reported rather than silently reinterpreted.
    if (!first) {
        for (const auto& nb : blocks) {
            for (const auto& ob : blocks_) {
                if (ob.set == nb.set && ob.binding == nb.binding && ob.size != nb.size) {
                    lastError_ = "uniform block '" + nb.name + "' changed size from " +
                                 std::to_string(ob.size) + " to " + std::to_string(nb.size) +
                                 "; restart to apply the new layout";
                    return false;
                }
            }
        }
    }

    rhi::ShaderModuleDesc desc;
    desc.spirv = std::move(result.spirv);
    desc.label = path_.string();
    desc.stage = stageFromExtension(path_);
    try {
        module_ = device_.createShaderModule(desc);
    } catch (const std::exception& e) {
        lastError_ = e.what();
        return false;
    }
    blocks_ = std::move(blocks);
    lastError_.clear();
    ++version_;
    return true;
}

#endif

} // namespace darling::shader
