#pragma once

#include "darling/platform/Input.h"

#include <functional>
#include <memory>
#include <string>

namespace darling::rhi {
class Device;
}

namespace darling::platform {

struct AppConfig {
    std::string title = "darling";
    uint32_t width = 1280, height = 720;
    /// Web: CSS selector of the canvas element. Ignored on desktop.
    std::string canvasSelector = "#canvas";
};

/// Application interface; each platform owns the main loop (plan §5.3), so app code never
/// sees the difference between `while(!shouldClose)` and requestAnimationFrame.
class App {
public:
    virtual ~App() = default;
    /// Device creation is asynchronous on the web, so init runs once the device is ready.
    virtual void onInit(rhi::Device& device) = 0;
    /// `input` holds this frame's state; mouse events over ImGui windows are not forwarded.
    virtual void onUpdate(float dt, const InputState& input) = 0;
    virtual void onRender() = 0;
    /// Called between ImGui::NewFrame and ImGui::Render; build UI with ImGui or darling::ui here.
    virtual void onGui() {}
    virtual void onResize(uint32_t width, uint32_t height) { (void)width; (void)height; }
    virtual void onShutdown() {}
};

/// Implemented by each platform backend (glfw / web). Returns the process exit code.
int run(const AppConfig& config, std::unique_ptr<App> app);

} // namespace darling::platform
