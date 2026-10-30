#pragma once

#include "darling/rhi/Device.h"

#include <webgpu/webgpu.h>

#include <memory>

namespace darling::rhi::webgpu {

/// The WebGPU implementation of the RHI. The platform layer owns instance/adapter/device creation
/// (they are asynchronous in the browser) and the swapchain; this class wraps the result.
class WebGPUDevice : public Device {
public:
    /// Takes a reference on `device`, `queue` and `surface`; `format` is the configured surface format.
    static std::unique_ptr<WebGPUDevice> create(WGPUInstance instance, WGPUDevice device,
                                                WGPUSurface surface, WGPUTextureFormat format);

    virtual WGPUDevice nativeDevice() const = 0;
    virtual WGPUQueue nativeQueue() const = 0;
    virtual WGPUTextureFormat surfaceFormat() const = 0;

    /// Configures the surface (swapchain) for the given pixel size. Call on start and on resize.
    virtual void configureSurface(uint32_t width, uint32_t height) = 0;
    /// Acquires this frame's surface texture. App render passes with a null target draw to it.
    virtual void beginFrame() = 0;
    virtual WGPUTextureView surfaceView() const = 0;
};

} // namespace darling::rhi::webgpu
