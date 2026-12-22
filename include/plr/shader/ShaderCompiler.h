#pragma once

#include "plr/rhi/Types.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace plr::shader {

struct CompileResult {
    bool ok = false;
    std::vector<uint32_t> spirv;
    /// Compiler diagnostics. Includes are reported by their file name and line.
    std::string log;
    /// Every file that went into the result (main file and includes), for hot reload.
    std::vector<std::filesystem::path> dependencies;
};

/// Compiles Vulkan-style GLSL 450 (layout(set=, binding=), uniform blocks, no loose uniforms) to
/// SPIR-V. `#include "..."` needs `#extension GL_GOOGLE_include_directive : require` and is
/// resolved relative to the including file, then against `includeDirs`.
CompileResult compileGlsl(rhi::ShaderStage stage, std::string_view source, const std::string& name,
                          const std::vector<std::filesystem::path>& includeDirs = {});

/// Stage is derived from the extension (.vert, .frag, .comp).
CompileResult compileGlslFile(const std::filesystem::path& path,
                              const std::vector<std::filesystem::path>& includeDirs = {});

/// A texture and sampler that the shader combines (`sampler3D(tex, smp)`). GLSL has combined
/// samplers only, so the OpenGL backend binds the sampler object to the texture unit.
/// Texels fetched without a sampler (`texelFetch(texture2D, ...)`).
constexpr uint32_t kNoSampler = 0xffffffffu;

struct SamplerPair {
    uint32_t textureBinding = 0; // flat binding index; also the texture unit
    uint32_t samplerBinding = 0; // flat binding index of the Sampler entry, or kNoSampler
};

/// Cross-compiles SPIR-V to GLSL 430 core for the OpenGL backend. Bindings are flattened to
/// `set * 16 + binding` (rhi::flatBindingIndex). Returns false and fills `error` on failure.
bool spirvToGlsl430(const std::vector<uint32_t>& spirv, std::string& glsl, std::string& error,
                    std::vector<SamplerPair>* samplerPairs = nullptr);

/// Cross-compiles SPIR-V of a vertex or fragment shader to GLSL ES 3.00 for the WebGL 2 backend.
/// That language has no layout(binding), so the names carry it: uniform blocks are called
/// `plr_ub_<flat>`, combined samplers `plr_tex_<flat texture>_<flat sampler>` (the last part is
/// `none` for kNoSampler). Fails for compute shaders and storage buffers, which it lacks.
bool spirvToGlslEs300(const std::vector<uint32_t>& spirv, std::string& glsl, std::string& error);

struct BlockMember {
    std::string name;
    uint32_t offset = 0;
    uint32_t size = 0;
};

struct BlockInfo {
    std::string name;
    uint32_t set = 0, binding = 0;
    uint32_t size = 0; // std140/std430 size of the block
    bool isUniform = true; // false: storage buffer
    std::vector<BlockMember> members;
    /// Size to bind and allocate: WGSL rounds a uniform struct up to 16 bytes, and WebGPU rejects a
    /// binding smaller than that.
    uint32_t alignedSize() const { return (size + 15u) & ~15u; }
};

/// Reflects uniform and storage blocks. Used to validate C++ structs against shaders and to
/// write PropertySystem values at the reported offsets.
bool reflectBlocks(const std::vector<uint32_t>& spirv, std::vector<BlockInfo>& blocks,
                   std::string& error);

/// Polls modification times of a set of files; used for shader hot reload in debug builds.
class FileWatcher {
public:
    void track(const std::vector<std::filesystem::path>& files);
    /// True once if any tracked file changed (or disappeared) since the last call.
    bool pollChanged();

private:
    struct Entry {
        std::filesystem::path path;
        std::filesystem::file_time_type time;
    };
    std::vector<Entry> files_;
};

} // namespace plr::shader
