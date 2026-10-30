#pragma once

#include "darling/rhi/Commands.h"

#include <functional>
#include <span>

namespace darling::rhi {

enum class Backend { OpenGL, WebGPU };

class Device {
public:
    virtual ~Device() = default;

    virtual Backend backend() const = 0;
    virtual const Limits& limits() const = 0;
    virtual const Features& features() const = 0;

    virtual std::unique_ptr<Buffer> createBuffer(const BufferDesc& desc) = 0;
    virtual std::unique_ptr<Texture> createTexture(const TextureDesc& desc) = 0;
    virtual std::unique_ptr<Sampler> createSampler(const SamplerDesc& desc) = 0;
    virtual std::unique_ptr<ShaderModule> createShaderModule(const ShaderModuleDesc& desc) = 0;
    virtual std::unique_ptr<BindGroupLayout> createBindGroupLayout(const BindGroupLayoutDesc&) = 0;
    virtual std::unique_ptr<BindGroup> createBindGroup(const BindGroupDesc& desc) = 0;
    virtual std::unique_ptr<RenderPipeline> createRenderPipeline(const RenderPipelineDesc&) = 0;
    virtual std::unique_ptr<ComputePipeline> createComputePipeline(const ComputePipelineDesc&) = 0;

    virtual std::unique_ptr<CommandEncoder> createCommandEncoder() = 0;
    virtual void submit(CommandEncoder& encoder) = 0;

    /// Like wgpuQueueWriteBuffer: contents apply at submit time on WebGPU.
    virtual void writeBuffer(Buffer& buffer, uint64_t offset, std::span<const std::byte> data) = 0;
    virtual void writeTexture(Texture& texture, std::span<const std::byte> data) = 0;

    /// Readback is always asynchronous (mapAsync on WebGPU); the callback fires on a later
    /// poll()/frame. There is deliberately no synchronous variant.
    using ReadbackCallback = std::function<void(std::span<const std::byte>)>;
    virtual void readBufferAsync(Buffer& buffer, uint64_t offset, uint64_t size,
                                 ReadbackCallback callback) = 0;
    /// Reads mip 0 of a 2D texture as tightly packed rows (top row first).
    virtual void readTextureAsync(Texture& texture, ReadbackCallback callback) = 0;
    virtual void poll() = 0;
};

} // namespace darling::rhi
