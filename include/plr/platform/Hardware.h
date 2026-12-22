#pragma once

#include "plr/core/Quality.h"

#include <optional>
#include <string>

namespace plr::rhi {
class Device;
}

namespace plr::platform {

/// What is known about the machine's graphics power. Browsers do not say how fast a GPU is or how
/// much memory it has, but most of them name it.
struct Hardware {
    std::string gpu;        ///< as the driver or browser names it; may be vague or empty
    bool touchOnly = false; ///< a phone or tablet
    bool compute = true;    ///< rhi::Features::compute
};

Hardware detectHardware(const rhi::Device& device);

/// The quality to start with: high for desktop graphics cards and the large Apple chips, medium for
/// recent integrated and phone GPUs, low for older ones and software rendering. An unknown GPU is
/// medium on a computer and low on a phone.
core::Quality suggestQuality(const Hardware& hardware);

/// The quality asked for from outside, which goes before the suggested one: PLR_QUALITY=low|medium|high
/// in the environment, on the web `?quality=` in the page's address.
std::optional<core::Quality> requestedQuality();

} // namespace plr::platform
