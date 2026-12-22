#pragma once

#include "plr/rhi/Types.h"

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace plr::rhi {

/// `usage` must name every way the buffer will be used (WebGPU validates it).
struct BufferDesc {
    uint64_t size = 0;
    BufferUsage usage = BufferUsage::None;
    std::string label;
};

/// GPU memory for vertices, indices, uniforms or storage. Upload with Device::writeBuffer.
class Buffer {
public:
    virtual ~Buffer() = default;
    virtual uint64_t size() const = 0;
    virtual BufferUsage usage() const = 0;
};

/// A 2D or 3D texture. `depth` is the number of slices for D3 and ignored for D2.
struct TextureDesc {
    TextureDimension dimension = TextureDimension::D2;
    uint32_t width = 1, height = 1, depth = 1;
    Format format = Format::RGBA8Unorm;
    TextureUsage usage = TextureUsage::Sampled;
    uint32_t mipLevels = 1;
    std::string label;
};

/// Sampled, used as a storage image, or rendered into, according to TextureDesc::usage.
class Texture {
public:
    virtual ~Texture() = default;
    virtual const TextureDesc& desc() const = 0;
    /// Backend object for interop (OpenGL: texture name). Used to show textures in ImGui.
    virtual uint64_t nativeHandle() const = 0;
};

struct SamplerDesc {
    FilterMode magFilter = FilterMode::Linear;
    FilterMode minFilter = FilterMode::Linear;
    FilterMode mipFilter = FilterMode::Linear;
    AddressMode addressU = AddressMode::ClampToEdge;
    AddressMode addressV = AddressMode::ClampToEdge;
    AddressMode addressW = AddressMode::ClampToEdge;
};

/// Filtering and addressing for sampled textures; bound separately from the texture.
class Sampler {
public:
    virtual ~Sampler() = default;
};

/// Shader source is the Vulkan-style GLSL 450 described in plan §6. Each backend consumes
/// its cross-compiled form; the RHI only sees the stage and the SPIR-V/entry description.
struct ShaderModuleDesc {
    ShaderStage stage = ShaderStage::None;
    std::string entryPoint = "main";
    std::vector<uint32_t> spirv; // OpenGL: cross-compiled to GLSL 430
    std::string wgsl;            // WebGPU: produced at build time (Naga) from the same GLSL
    std::string glslEs;          // WebGL 2: produced at build time (SPIRV-Cross), GLSL ES 3.00
    std::string label;
};

class ShaderModule {
public:
    virtual ~ShaderModule() = default;
    virtual ShaderStage stage() const = 0;
};

} // namespace plr::rhi
