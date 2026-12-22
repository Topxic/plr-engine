// Web platform: emscripten's GLFW port provides the canvas, input and resize; WebGPU device
// creation is asynchronous, so App::onInit runs from the device callback and the frame loop is
// requestAnimationFrame (emscripten_set_main_loop_arg).
#include "../glfw/GlfwInput.h"
#include "../../rhi/webgpu/WebGPUDevice.h"

#include "plr/platform/App.h"
#include "plr/platform/Touch.h"
#include "plr/ui/Gui.h"

#include <emscripten/emscripten.h>
#include <GLFW/emscripten_glfw3.h>

#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_wgpu.h>

#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <span>
#include <vector>

namespace plr::rhi::webgpu {
void uncapturedErrorCallback(WGPUDevice const*, WGPUErrorType, WGPUStringView, void*, void*);
}

// clang-format off
/// The GLFW port turns the first finger into the left mouse button, which would press buttons
/// when scrolling a panel and never turn the camera. These listeners come first and keep the
/// touches from it; TouchGestures decides what they mean.
EM_JS(void, plr_js_listen_for_touches, (const char* selector), {
    const canvas = document.querySelector(UTF8ToString(selector));
    const listener = (e) => {
        if (e.target !== canvas) return;
        e.preventDefault();
        e.stopImmediatePropagation();
        if (e.type === 'touchstart') canvas.focus({preventScroll: true});
        const box = canvas.getBoundingClientRect();
        const x = (touch) => touch ? touch.clientX - box.left : 0;
        const y = (touch) => touch ? touch.clientY - box.top : 0;
        const down = e.targetTouches;
        _plr_web_touches(down.length, x(down[0]), y(down[0]), x(down[1]), y(down[1]));
    };
    for (const type of ['touchstart', 'touchmove', 'touchend', 'touchcancel'])
        window.addEventListener(type, listener, {capture: true, passive: false});
})

/// Lets the page around the demo have the wheel, except over panels.
EM_JS(void, plr_js_leave_wheel_to_page, (), {
    window.addEventListener('wheel', (e) => {
        if (!_plr_web_wants_wheel()) e.stopImmediatePropagation();
    }, {capture: true, passive: true});
})
// clang-format on

namespace plr::platform {
namespace {

struct Web {
    AppConfig config;
    std::unique_ptr<App> app;
    GLFWwindow* window = nullptr;
    WGPUInstance instance = nullptr;
    WGPUSurface surface = nullptr;
    WGPUAdapter adapter = nullptr;
    WGPUDevice device = nullptr;
    WGPUTextureFormat format = WGPUTextureFormat_Undefined;
    std::unique_ptr<rhi::webgpu::WebGPUDevice> rhi;
    WindowState input;
    int fbw = 0, fbh = 0;
    double last = 0;
    TouchGestures touch;
    bool touching = false;           // fingers are in use, not the mouse
    bool touchPressed = false;       // the left button as the gestures last set it
    glm::dvec2 mouse{0};             // last mouse position, to notice when the mouse is used again
    bool reported = false;           // told the page that the first frame is on screen
};
Web* g = nullptr;

void fail(const char* what) {
    std::fprintf(stderr, "[plr:web] %s\n", what);
    EM_ASM({ document.title = 'WebGPU unavailable'; });
    EM_ASM({ globalThis.plrFailed?.(UTF8ToString($0)); }, what);
}

/// Gives this frame's gestures to ImGui and the app. Between ImGui_ImplGlfw_NewFrame (which
/// reports the mouse) and ImGui::NewFrame; returns how far a panel is to be scrolled after it.
float applyTouches(Web& w, float dt) {
    glm::dvec2 mouse;
    glfwGetCursorPos(w.window, &mouse.x, &mouse.y);
    if (mouse != w.mouse && !w.touchPressed) w.touching = false;
    w.mouse = mouse;

    const auto t = w.touch.update(dt, [](glm::vec2) {
        if (ui::gizmoCapturingMouse()) return TouchTarget::Handle;
        return ui::sceneHovered() ? TouchTarget::Scene : TouchTarget::Panel;
    });
    ui::setTouchInput(w.touching);
    if (!w.touching) return 0;

    ImGuiIO& io = ImGui::GetIO();
    InputState& input = w.input.input;
    io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
    if (t.hasPointer) {
        io.AddMousePosEvent(t.pointer.x, t.pointer.y);
        input.setMousePosition(t.pointer.x, t.pointer.y);
    } else {
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    }
    if (t.pressed != w.touchPressed) {
        w.touchPressed = t.pressed;
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, t.pressed);
        if (!t.pressed || !io.WantCaptureMouse) input.setMouseButton(MouseButton::Left, t.pressed);
    }
    input.addTouchDrag(t.drag.x, t.drag.y);
    input.addTouchZoom(t.zoom);
    return t.scroll;
}

void frame(void*) {
    auto& w = *g;
    glfwPollEvents(); // emscripten GLFW applies pending canvas resizes (window resize, fullscreen) here
    int fbw, fbh;
    glfwGetFramebufferSize(w.window, &fbw, &fbh);
    if (fbw <= 0 || fbh <= 0) return;
    if (fbw != w.fbw || fbh != w.fbh) {
        w.fbw = fbw, w.fbh = fbh;
        w.rhi->configureSurface(uint32_t(fbw), uint32_t(fbh));
        w.app->onResize(uint32_t(fbw), uint32_t(fbh));
    }
    w.rhi->beginFrame();
    if (!w.rhi->surfaceView()) return; // surface lost or not ready: skip this frame

    ImGui_ImplWGPU_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    const double now = glfwGetTime();
    const float scroll = applyTouches(w, float(now - w.last));
    ImGui::NewFrame();
    ui::touchScroll(scroll);
    ui::dockspace();
    w.app->onGui();

    w.app->onUpdate(float(now - w.last), w.input.input);
    w.last = now;

    {   // Clear the surface; ImGui windows are drawn on top of whatever the app renders into it.
        auto encoder = w.rhi->createCommandEncoder();
        rhi::RenderPassDesc desc;
        desc.colorAttachments = {{nullptr, rhi::LoadOp::Clear, {0.06f, 0.06f, 0.07f, 1.f}}};
        encoder->beginRenderPass(desc)->end();
        w.rhi->submit(*encoder);
    }
    w.app->onRender();
    w.rhi->poll();

    ImGui::Render();
    {
        WGPUCommandEncoderDescriptor ed = WGPU_COMMAND_ENCODER_DESCRIPTOR_INIT;
        WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(w.device, &ed);
        WGPURenderPassColorAttachment color = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
        color.view = w.rhi->surfaceView();
        color.loadOp = WGPULoadOp_Load;
        color.storeOp = WGPUStoreOp_Store;
        WGPURenderPassDescriptor pd = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
        pd.colorAttachmentCount = 1;
        pd.colorAttachments = &color;
        WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &pd);
        ImGui_ImplWGPU_RenderDrawData(ImGui::GetDrawData(), pass);
        wgpuRenderPassEncoderEnd(pass);
        wgpuRenderPassEncoderRelease(pass);
        WGPUCommandBufferDescriptor cd = WGPU_COMMAND_BUFFER_DESCRIPTOR_INIT;
        WGPUCommandBuffer cmd = wgpuCommandEncoderFinish(enc, &cd);
        wgpuQueueSubmit(w.rhi->nativeQueue(), 1, &cmd);
        wgpuCommandBufferRelease(cmd);
        wgpuCommandEncoderRelease(enc);
    }
    w.input.input.endFrame();
    if (!w.reported) {
        w.reported = true;
        EM_ASM({ globalThis.plrReady?.(); });
    }
}

void start() {
    auto& w = *g;
    w.rhi = rhi::webgpu::WebGPUDevice::create(w.instance, w.device, w.surface, w.format);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard; // no docking: the scene stays put
    ImGui::GetIO().IniFilename = nullptr; // no imgui.ini in the browser
    ImGui::StyleColorsDark();
    installInputCallbacks(w.window, w.input); // before ImGui, so it chains these
    ImGui_ImplGlfw_InitForOther(w.window, true);
    ImGui_ImplWGPU_InitInfo info;
    info.Device = w.device;
    info.RenderTargetFormat = w.format;
    ImGui_ImplWGPU_Init(&info);

    w.input.app = w.app.get();
    w.app->onInit(*w.rhi);
    w.last = glfwGetTime();
    emscripten_set_main_loop_arg(frame, nullptr, 0, false);
}

void onDevice(WGPURequestDeviceStatus status, WGPUDevice device, WGPUStringView message, void*, void*) {
    if (status != WGPURequestDeviceStatus_Success) {
        std::fprintf(stderr, "[plr:web] device request failed: %.*s\n", int(message.length), message.data);
        return fail("could not create a WebGPU device");
    }
    g->device = device;
    start();
}

void onAdapter(WGPURequestAdapterStatus status, WGPUAdapter adapter, WGPUStringView message, void*, void*) {
    if (status != WGPURequestAdapterStatus_Success) {
        std::fprintf(stderr, "[plr:web] adapter request failed: %.*s\n", int(message.length), message.data);
        return fail("no WebGPU adapter");
    }
    auto& w = *g;
    w.adapter = adapter;

    // Use what the adapter offers for the limits the showcases care about (big storage buffers).
    WGPULimits supported = WGPU_LIMITS_INIT;
    wgpuAdapterGetLimits(adapter, &supported);
    WGPULimits required = WGPU_LIMITS_INIT;
    required.maxStorageBufferBindingSize = supported.maxStorageBufferBindingSize;
    required.maxBufferSize = supported.maxBufferSize;
    required.maxStorageBuffersPerShaderStage = supported.maxStorageBuffersPerShaderStage;

    std::vector<WGPUFeatureName> features;
    if (wgpuAdapterHasFeature(adapter, WGPUFeatureName_Float32Filterable))
        features.push_back(WGPUFeatureName_Float32Filterable);

    // Surface format: RGBA8 matches the pipelines the apps build for offscreen targets.
    WGPUSurfaceCapabilities caps = WGPU_SURFACE_CAPABILITIES_INIT;
    wgpuSurfaceGetCapabilities(w.surface, adapter, &caps);
    w.format = caps.formatCount ? caps.formats[0] : WGPUTextureFormat_BGRA8Unorm;
    for (size_t i = 0; i < caps.formatCount; ++i)
        if (caps.formats[i] == WGPUTextureFormat_RGBA8Unorm) w.format = caps.formats[i];
    wgpuSurfaceCapabilitiesFreeMembers(caps);

    WGPUDeviceDescriptor dd = WGPU_DEVICE_DESCRIPTOR_INIT;
    dd.requiredLimits = &required;
    dd.requiredFeatureCount = features.size();
    dd.requiredFeatures = features.data();
    dd.uncapturedErrorCallbackInfo.callback = &rhi::webgpu::uncapturedErrorCallback;
    WGPURequestDeviceCallbackInfo cb = WGPU_REQUEST_DEVICE_CALLBACK_INFO_INIT;
    cb.mode = WGPUCallbackMode_AllowSpontaneous;
    cb.callback = &onDevice;
    wgpuAdapterRequestDevice(adapter, &dd, cb);
}

} // namespace

extern "C" {
/// Called by the listeners above: how many fingers are down, and where the first two are.
EMSCRIPTEN_KEEPALIVE void plr_web_touches(int count, float ax, float ay, float bx, float by) {
    const glm::vec2 fingers[] = {{ax, ay}, {bx, by}};
    g->touching = true;
    g->touch.setTouches(std::span(fingers, size_t(std::clamp(count, 0, 2))));
}
EMSCRIPTEN_KEEPALIVE int plr_web_wants_wheel() {
    return ImGui::GetCurrentContext() && ImGui::GetIO().WantCaptureMouse;
}
}

int run(const AppConfig& config, std::unique_ptr<App> app) {
    g = new Web;
    g->config = config;
    g->app = std::move(app);

    if (!glfwInit()) return 1;
    emscripten_glfw_set_next_window_canvas_selector(config.canvasSelector.c_str());
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    g->window = glfwCreateWindow(int(config.width), int(config.height), config.title.c_str(), nullptr, nullptr);
    if (!g->window) return 1;
    plr_js_listen_for_touches(config.canvasSelector.c_str());
    if (!config.captureWheel) plr_js_leave_wheel_to_page();
    emscripten_glfw_make_canvas_resizable(g->window, "window", nullptr); // follow the page size

    g->instance = wgpuCreateInstance(nullptr);
    WGPUEmscriptenSurfaceSourceCanvasHTMLSelector canvas = WGPU_EMSCRIPTEN_SURFACE_SOURCE_CANVAS_HTML_SELECTOR_INIT;
    canvas.selector = WGPUStringView{config.canvasSelector.c_str(), WGPU_STRLEN};
    WGPUSurfaceDescriptor sd = WGPU_SURFACE_DESCRIPTOR_INIT;
    sd.nextInChain = &canvas.chain;
    g->surface = wgpuInstanceCreateSurface(g->instance, &sd);

    WGPURequestAdapterOptions opts = WGPU_REQUEST_ADAPTER_OPTIONS_INIT;
    opts.compatibleSurface = g->surface;
    WGPURequestAdapterCallbackInfo cb = WGPU_REQUEST_ADAPTER_CALLBACK_INFO_INIT;
    cb.mode = WGPUCallbackMode_AllowSpontaneous;
    cb.callback = &onAdapter;
    wgpuInstanceRequestAdapter(g->instance, &opts, cb);
    return 0; // the rest happens in callbacks and the animation-frame loop
}

} // namespace plr::platform
