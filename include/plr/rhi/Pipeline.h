#pragma once

#include "plr/rhi/Resources.h"

namespace plr::rhi {

struct BindGroupLayoutEntry {
    uint32_t binding = 0;
    BindingType type = BindingType::UniformBuffer;
    ShaderStage visibility = ShaderStage::None;
    bool hasDynamicOffset = false; // uniform/storage buffers only
    /// Texture entries (SampledTexture, StorageTexture): WebGPU needs these in the layout.
    TextureDimension textureDimension = TextureDimension::D2;
    Format storageFormat = Format::RGBA8Unorm; // StorageTexture only
    bool filterable = true;                    // SampledTexture / Sampler: float32 needs a feature
};

struct BindGroupLayoutDesc {
    std::vector<BindGroupLayoutEntry> entries;
};

class BindGroupLayout {
public:
    virtual ~BindGroupLayout() = default;
};

struct BindGroupEntry {
    uint32_t binding = 0;
    Buffer* buffer = nullptr;
    uint64_t offset = 0;
    uint64_t size = 0; // 0 = whole buffer from offset
    Texture* texture = nullptr;
    /// For Sampler entries. Textures and samplers are separate bindings, as in WGSL; the OpenGL
    /// backend recombines them (SPIRV-Cross) when it builds the program.
    Sampler* sampler = nullptr;
};

struct BindGroupDesc {
    BindGroupLayout* layout = nullptr;
    std::vector<BindGroupEntry> entries;
};

/// Cheap to create and swap: ping-pong buffers are two prebuilt BindGroups (plan §5.2).
class BindGroup {
public:
    virtual ~BindGroup() = default;
};

struct VertexAttribute {
    uint32_t location = 0;
    Format format = Format::RGBA32Float;
    uint32_t offset = 0;
};

struct VertexBufferLayout {
    uint32_t stride = 0;
    bool perInstance = false;
    std::vector<VertexAttribute> attributes;
};

struct RenderPipelineDesc {
    ShaderModule* vertex = nullptr;
    ShaderModule* fragment = nullptr;
    std::vector<BindGroupLayout*> bindGroupLayouts; // index = group
    std::vector<VertexBufferLayout> vertexBuffers;
    PrimitiveTopology topology = PrimitiveTopology::TriangleList;
    std::vector<Format> colorFormats;
    Format depthFormat = Format::Undefined;
    bool depthWrite = true;
    /// Lays the colour over what is there by its alpha. An opaque target stays opaque.
    bool blendEnabled = false;
    bool cullBackFaces = false; // counter-clockwise front faces
    std::string label;
};

class RenderPipeline {
public:
    virtual ~RenderPipeline() = default;
};

struct ComputePipelineDesc {
    ShaderModule* compute = nullptr;
    std::vector<BindGroupLayout*> bindGroupLayouts;
    std::string label;
};

class ComputePipeline {
public:
    virtual ~ComputePipeline() = default;
};

} // namespace plr::rhi
