#pragma once

#include "plr/platform/Input.h"

#include <functional>
#include <memory>
#include <string>

namespace plr::rhi {
class Device;
}

namespace plr::platform {

struct AppConfig {
    std::string title = "plr";
    uint32_t width = 1280, height = 720;
    /// Web: CSS selector of the canvas element. Ignored on desktop.
    std::string canvasSelector = "#canvas";
    /// Web: whether the wheel over the scene belongs to the app. Apps that do not use it should say
    /// false, so that it scrolls the page around the demo. Panels always get the wheel.
    bool captureWheel = true;
    /// Web: apps that cannot work without compute shaders (rhi::Features::compute) say true. Where
    /// the browser has no WebGPU they report that instead of starting on WebGL 2.
    bool requiresCompute = false;
    /// Web: the first finger is the left mouse button, from the moment it touches the screen. For
    /// games and for apps that are drawn on with a finger. Otherwise a finger on the scene moves the
    /// camera, and a tap only counts once the finger is lifted (Touch.h).
    bool touchIsMouse = false;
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
    /// Called between ImGui::NewFrame and ImGui::Render; build UI with ImGui or plr::ui here.
    virtual void onGui() {}
    virtual void onResize(uint32_t width, uint32_t height) { (void)width; (void)height; }
    virtual void onShutdown() {}
};

/// Implemented by each platform backend (glfw / web). Returns the process exit code.
int run(const AppConfig& config, std::unique_ptr<App> app);

} // namespace plr::platform
