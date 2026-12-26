#pragma once

#include <cstdint>
#include <string_view>

namespace plr::rhi {

/// Texture/vertex formats shared by both backends. Only formats that are
/// renderable/filterable on core WebGPU are listed (see plan §6.3).
enum class Format : uint8_t {
    Undefined,
    R8Unorm,
    RG8Unorm,
    RGBA8Unorm,
    RGBA8UnormSrgb,
    BGRA8Unorm,
    R16Float,
    RGBA16Float,
    R32Float,
    RG32Float,
    RGB32Float, // vertex attributes only
    RGBA32Float, // not filterable on the web unless float32-filterable is present
    Depth24Plus,
    Depth32Float,
};

/// Bit flags, as WebGPU requires usage to be declared at creation time.
enum class BufferUsage : uint32_t {
    None = 0,
    MapRead = 1 << 0,
    MapWrite = 1 << 1,
    CopySrc = 1 << 2,
    CopyDst = 1 << 3,
    Index = 1 << 4,
    Vertex = 1 << 5,
    Uniform = 1 << 6,
    Storage = 1 << 7,
    Indirect = 1 << 8, // holds the workgroup counts for ComputePass::dispatchIndirect
};

enum class TextureUsage : uint32_t {
    None = 0,
    CopySrc = 1 << 0,
    CopyDst = 1 << 1,
    Sampled = 1 << 2,
    Storage = 1 << 3,
    RenderTarget = 1 << 4,
};

enum class ShaderStage : uint32_t {
    None = 0,
    Vertex = 1 << 0,
    Fragment = 1 << 1,
    Compute = 1 << 2,
};

enum class TextureDimension : uint8_t { D2, D3 };
enum class FilterMode : uint8_t { Nearest, Linear };
enum class AddressMode : uint8_t { ClampToEdge, Repeat, MirrorRepeat };
enum class PrimitiveTopology : uint8_t { TriangleList, TriangleStrip, LineList, PointList };
enum class BindingType : uint8_t {
    UniformBuffer,
    StorageBuffer,
    ReadOnlyStorageBuffer,
    SampledTexture,
    StorageTexture,
    Sampler,
};
enum class LoadOp : uint8_t { Load, Clear };
enum class IndexFormat : uint8_t { Uint16, Uint32 };

#define PLR_ENUM_FLAGS(T)                                                                      \
    constexpr T operator|(T a, T b) {                                                              \
        return static_cast<T>(static_cast<uint32_t>(a) | static_cast<uint32_t>(b));                \
    }                                                                                              \
    constexpr T operator&(T a, T b) {                                                              \
        return static_cast<T>(static_cast<uint32_t>(a) & static_cast<uint32_t>(b));                \
    }                                                                                              \
    constexpr bool any(T a) { return static_cast<uint32_t>(a) != 0; }

PLR_ENUM_FLAGS(BufferUsage)
PLR_ENUM_FLAGS(TextureUsage)
PLR_ENUM_FLAGS(ShaderStage)
#undef PLR_ENUM_FLAGS

/// Device limits/features. Apps adapt to these instead of assuming desktop GL
/// limits. Defaults are the WebGPU baseline limits.
struct Limits {
    uint32_t maxStorageBuffersPerShaderStage = 8;
    uint64_t maxStorageBufferBindingSize = 128ull << 20;
    uint32_t maxComputeInvocationsPerWorkgroup = 256;
    uint32_t maxComputeWorkgroupSizeX = 256;
    uint32_t maxComputeWorkgroupSizeY = 256;
    uint32_t maxComputeWorkgroupSizeZ = 64;
    uint32_t minUniformBufferOffsetAlignment = 256;
    uint32_t minStorageBufferOffsetAlignment = 256;
    uint32_t maxUniformBufferBindingSize = 65536; // 16384 is what WebGL 2 guarantees
    uint32_t maxTextureDimension2D = 8192;
    uint32_t maxTextureDimension3D = 2048;
};

struct Features {
    bool float32Filterable = false;
    /// Compute pipelines, storage buffers and storage textures. False on WebGL 2, and on OpenGL
    /// when the environment variable PLR_NO_COMPUTE is set, to test the way around it.
    bool compute = true;
};

// ---- (group, binding) addressing --------------------------------------------------------

constexpr uint32_t kMaxBindingsPerGroup = 16;
constexpr uint32_t kMaxBindGroups = 4;

/// Flat binding index used by the OpenGL backend: `group * 16 + binding`.
constexpr uint32_t flatBindingIndex(uint32_t group, uint32_t binding) {
    return group * kMaxBindingsPerGroup + binding;
}

/// Rounds `size` up to `alignment` (a power of two). Used for dynamic-offset slots.
constexpr uint64_t alignUp(uint64_t size, uint64_t alignment) {
    return (size + alignment - 1) & ~(alignment - 1);
}

std::string_view toString(Format format);
/// Bytes per texel/element of `format`; 0 for Undefined.
uint32_t bytesPerTexel(Format format);

} // namespace plr::rhi
