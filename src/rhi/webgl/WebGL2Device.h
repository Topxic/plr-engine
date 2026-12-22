#pragma once

#include "plr/rhi/Device.h"

#include <memory>

namespace plr::rhi::webgl {

/// RHI on the current WebGL 2 context, for browsers without WebGPU. Needs the context extension
/// EXT_color_buffer_float, which the platform enables. `float32Filterable`: the context has
/// OES_texture_float_linear. A null render target is the canvas.
///
/// There is no compute (see Features::compute): creating a compute pipeline, or a buffer or texture
/// with Storage usage, throws. Texel (0, 0) of a render target is where gl_FragCoord is (0.5, 0.5),
/// as in WebGPU, but that is its bottom left corner on screen.
std::unique_ptr<Device> createDevice(bool float32Filterable);

} // namespace plr::rhi::webgl
