#pragma once

#include "plr/rhi/Commands.h"

#include <functional>
#include <span>
#include <string>

namespace plr::rhi {

enum class Backend { OpenGL, WebGPU, WebGL2 };

/// The GPU device: creates every resource and pipeline, uploads data and submits recorded work.
/// The interface follows WebGPU, so code written against it runs on both backends; the OpenGL
/// backend emulates WebGPU behaviour where the two differ (async readback, implicit barriers).
/// The WebGL 2 backend is for browsers without WebGPU. It has neither compute pipelines nor storage
/// buffers and textures (Features::compute is false): apps then compute in fragment shaders.
/// Created by the platform and passed to App::onInit; it outlives the app's resources.
/// Resources are owned by the returned unique_ptrs and must be destroyed before the device.
class Device {
public:
    virtual ~Device() = default;

    virtual Backend backend() const = 0;
    /// Limits of this device: OpenGL reports the driver's, WebGPU the adapter's. A default
    /// constructed Limits holds the WebGPU baseline; stay within it for code that must also run
    /// in the browser.
    virtual const Limits& limits() const = 0;
    /// Optional features (e.g. filtering of 32-bit float textures) present on this device.
    virtual const Features& features() const = 0;
    /// The GPU as the driver or browser names it, for people and for platform::detectHardware. May
    /// be vague ("Apple GPU") or empty; WebGPU gives the maker first.
    virtual std::string gpuName() const = 0;

    virtual std::unique_ptr<Buffer> createBuffer(const BufferDesc& desc) = 0;
    virtual std::unique_ptr<Texture> createTexture(const TextureDesc& desc) = 0;
    virtual std::unique_ptr<Sampler> createSampler(const SamplerDesc& desc) = 0;
    virtual std::unique_ptr<ShaderModule> createShaderModule(const ShaderModuleDesc& desc) = 0;
    virtual std::unique_ptr<BindGroupLayout> createBindGroupLayout(const BindGroupLayoutDesc&) = 0;
    virtual std::unique_ptr<BindGroup> createBindGroup(const BindGroupDesc& desc) = 0;
    virtual std::unique_ptr<RenderPipeline> createRenderPipeline(const RenderPipelineDesc&) = 0;
    virtual std::unique_ptr<ComputePipeline> createComputePipeline(const ComputePipelineDesc&) = 0;

    /// Records passes for one submission. Create one per frame (or per batch of work).
    virtual std::unique_ptr<CommandEncoder> createCommandEncoder() = 0;
    /// Executes everything recorded in `encoder`, in order. Pending writeBuffer/writeTexture
    /// calls are applied before the recorded work.
    virtual void submit(CommandEncoder& encoder) = 0;

    /// Like wgpuQueueWriteBuffer: contents apply at submit time on WebGPU.
    virtual void writeBuffer(Buffer& buffer, uint64_t offset, std::span<const std::byte> data) = 0;
    /// Uploads mip 0 of `texture`; `data` holds tightly packed rows (and slices, for 3D).
    virtual void writeTexture(Texture& texture, std::span<const std::byte> data) = 0;

    /// Readback is always asynchronous (mapAsync on WebGPU); the callback fires on a later
    /// poll()/frame. There is deliberately no synchronous variant.
    using ReadbackCallback = std::function<void(std::span<const std::byte>)>;
    virtual void readBufferAsync(Buffer& buffer, uint64_t offset, uint64_t size,
                                 ReadbackCallback callback) = 0;
    /// Reads mip 0 of a 2D texture as tightly packed rows (top row first).
    virtual void readTextureAsync(Texture& texture, ReadbackCallback callback) = 0;
    /// Processes finished GPU work and fires pending readback callbacks. The platform calls it
    /// every frame; tests and tools without a frame loop call it themselves.
    virtual void poll() = 0;
};

} // namespace plr::rhi
