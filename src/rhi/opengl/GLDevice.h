#pragma once

#include "plr/rhi/Device.h"

#include <cstdint>
#include <memory>

namespace plr::rhi::gl {

/// Requires a current OpenGL 4.3+ context and an initialised GLEW.
std::unique_ptr<Device> createDevice();

/// Number of GL errors reported by the backend's checks (debug builds) since startup.
uint32_t errorCount();

} // namespace plr::rhi::gl
