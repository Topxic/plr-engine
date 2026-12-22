// Web platform: emscripten's GLFW port provides the canvas, input and resize; WebGPU device
// creation is asynchronous, so App::onInit runs from the device callback and the frame loop is
// requestAnimationFrame (emscripten_set_main_loop_arg). Without a WebGPU device the app runs on
// WebGL 2 instead; `?backend=webgl2` in the page's address asks for that directly.
#include "../glfw/GlfwInput.h"
#include "../../rhi/webgl/WebGL2Device.h"
#include "../../rhi/webgpu/WebGPUDevice.h"

#include "plr/platform/App.h"
#include "plr/platform/Touch.h"
#include "plr/ui/Gui.h"

#include <emscripten/emscripten.h>
#include <emscripten/html5.h>
#include <GLES3/gl3.h>
#include <GLFW/emscripten_glfw3.h>

#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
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

/// Whether the page's address asks for WebGL 2.
EM_JS(int, plr_js_wants_webgl2, (), {
    return new URLSearchParams(location.search).get('backend') === 'webgl2' ? 1 : 0;
})

/// A lost WebGL context (the GPU was reset, or the browser needed it back) ends the app.
EM_JS(void, plr_js_watch_context, (const char* selector), {
    document.querySelector(UTF8ToString(selector)).addEventListener('webglcontextlost', () => {
        globalThis.plrFailed?.('the WebGL context was lost');
    });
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
    std::unique_ptr<rhi::webgpu::WebGPUDevice> webgpu; // one of these two
    std::unique_ptr<rhi::Device> webgl;
    rhi::Device& rhi() { return webgpu ? *webgpu : *webgl; }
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
    EM_ASM({ document.title = 'Demo unavailable'; });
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

/// Clears the canvas; ImGui windows are drawn on top of whatever the app renders into it.
void clearCanvas(Web& w) {
    auto encoder = w.rhi().createCommandEncoder();
    rhi::RenderPassDesc desc;
    desc.colorAttachments = {{nullptr, rhi::LoadOp::Clear, {0.06f, 0.06f, 0.07f, 1.f}}};
    encoder->beginRenderPass(desc)->end();
    w.rhi().submit(*encoder);
}

void drawGui(Web& w) {
    if (w.webgl) {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        return;
    }
    WGPUCommandEncoderDescriptor ed = WGPU_COMMAND_ENCODER_DESCRIPTOR_INIT;
    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(w.device, &ed);
    WGPURenderPassColorAttachment color = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
    color.view = w.webgpu->surfaceView();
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
    wgpuQueueSubmit(w.webgpu->nativeQueue(), 1, &cmd);
    wgpuCommandBufferRelease(cmd);
    wgpuCommandEncoderRelease(enc);
}

void frame(void*) {
    auto& w = *g;
    glfwPollEvents(); // emscripten GLFW applies pending canvas resizes (window resize, fullscreen) here
    int fbw, fbh;
    glfwGetFramebufferSize(w.window, &fbw, &fbh);
    if (fbw <= 0 || fbh <= 0) return;
    if (fbw != w.fbw || fbh != w.fbh) {
        w.fbw = fbw, w.fbh = fbh;
        if (w.webgpu) w.webgpu->configureSurface(uint32_t(fbw), uint32_t(fbh));
        else glViewport(0, 0, fbw, fbh);
        w.app->onResize(uint32_t(fbw), uint32_t(fbh));
    }
    if (w.webgpu) {
        w.webgpu->beginFrame();
        if (!w.webgpu->surfaceView()) return; // surface lost or not ready: skip this frame
        ImGui_ImplWGPU_NewFrame();
    } else {
        ImGui_ImplOpenGL3_NewFrame();
    }
    ImGui_ImplGlfw_NewFrame();
    const double now = glfwGetTime();
    const float scroll = applyTouches(w, float(now - w.last));
    ImGui::NewFrame();
    ui::touchScroll(scroll);
    ui::dockspace();
    w.app->onGui();

    w.app->onUpdate(float(now - w.last), w.input.input);
    w.last = now;

    clearCanvas(w);
    w.app->onRender();
    w.rhi().poll();

    ImGui::Render();
    drawGui(w);
    w.input.input.endFrame();
    if (!w.reported) {
        w.reported = true;
        EM_ASM({ globalThis.plrReady?.(); });
    }
}

/// Once there is a device: ImGui, the app, and the frame loop.
void start() {
    auto& w = *g;
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard; // no docking: the scene stays put
    ImGui::GetIO().IniFilename = nullptr; // no imgui.ini in the browser
    ImGui::StyleColorsDark();
    installInputCallbacks(w.window, w.input); // before ImGui, so it chains these
    ImGui_ImplGlfw_InitForOther(w.window, true);
    if (w.webgpu) {
        ImGui_ImplWGPU_InitInfo info;
        info.Device = w.device;
        info.RenderTargetFormat = w.format;
        ImGui_ImplWGPU_Init(&info);
    } else {
        ImGui_ImplOpenGL3_Init("#version 300 es");
    }
    ui::setTexturesBottomUp(w.webgl != nullptr);

    w.input.app = w.app.get();
    w.app->onInit(w.rhi());
    w.last = glfwGetTime();
    emscripten_set_main_loop_arg(frame, nullptr, 0, false);
}

void startWebGL2() {
    auto& w = *g;
    if (w.config.requiresCompute) return fail("unsupported");
    EmscriptenWebGLContextAttributes attributes;
    emscripten_webgl_init_context_attributes(&attributes);
    attributes.majorVersion = 2;
    attributes.alpha = false;
    attributes.depth = attributes.stencil = attributes.antialias = false; // apps render to textures
    attributes.powerPreference = EM_WEBGL_POWER_PREFERENCE_HIGH_PERFORMANCE;
    const char* canvas = w.config.canvasSelector.c_str();
    const EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context = emscripten_webgl_create_context(canvas, &attributes);
    // Apps without compute shaders keep their data in float textures, so rendering to those is a must.
    if (context <= 0 || emscripten_webgl_make_context_current(context) != EMSCRIPTEN_RESULT_SUCCESS ||
        !emscripten_webgl_enable_extension(context, "EXT_color_buffer_float"))
        return fail("unsupported");
    plr_js_watch_context(canvas);
    std::printf("[plr:web] running on WebGL 2\n");
    w.webgl = rhi::webgl::createDevice(emscripten_webgl_enable_extension(context, "OES_texture_float_linear"));
    start();
}

void onDevice(WGPURequestDeviceStatus status, WGPUDevice device, WGPUStringView message, void*, void*) {
    if (status != WGPURequestDeviceStatus_Success) {
        std::fprintf(stderr, "[plr:web] device request failed: %.*s\n", int(message.length), message.data);
        return startWebGL2();
    }
    auto& w = *g;
    w.device = device;

    // Only now: a canvas that has been given to WebGPU can no longer be used by WebGL.
    WGPUEmscriptenSurfaceSourceCanvasHTMLSelector canvas = WGPU_EMSCRIPTEN_SURFACE_SOURCE_CANVAS_HTML_SELECTOR_INIT;
    canvas.selector = WGPUStringView{w.config.canvasSelector.c_str(), WGPU_STRLEN};
    WGPUSurfaceDescriptor sd = WGPU_SURFACE_DESCRIPTOR_INIT;
    sd.nextInChain = &canvas.chain;
    w.surface = wgpuInstanceCreateSurface(w.instance, &sd);

    // Surface format: RGBA8 matches the pipelines the apps build for offscreen targets.
    WGPUSurfaceCapabilities caps = WGPU_SURFACE_CAPABILITIES_INIT;
    wgpuSurfaceGetCapabilities(w.surface, w.adapter, &caps);
    w.format = caps.formatCount ? caps.formats[0] : WGPUTextureFormat_BGRA8Unorm;
    for (size_t i = 0; i < caps.formatCount; ++i)
        if (caps.formats[i] == WGPUTextureFormat_RGBA8Unorm) w.format = caps.formats[i];
    wgpuSurfaceCapabilitiesFreeMembers(caps);

    w.webgpu = rhi::webgpu::WebGPUDevice::create(w.instance, w.device, w.surface, w.format);
    start();
}

void onAdapter(WGPURequestAdapterStatus status, WGPUAdapter adapter, WGPUStringView message, void*, void*) {
    if (status != WGPURequestAdapterStatus_Success) {
        std::fprintf(stderr, "[plr:web] no WebGPU adapter: %.*s\n", int(message.length), message.data);
        return startWebGL2();
    }
    g->adapter = adapter;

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
    ui::setTouchDevice(EM_ASM_INT({ return matchMedia('(hover: none) and (pointer: coarse)').matches ? 1 : 0; }));
    if (!config.captureWheel) plr_js_leave_wheel_to_page();
    emscripten_glfw_make_canvas_resizable(g->window, "window", nullptr); // follow the page size

    if (plr_js_wants_webgl2() || !EM_ASM_INT({ return navigator.gpu ? 1 : 0; })) {
        startWebGL2();
        return 0;
    }
    g->instance = wgpuCreateInstance(nullptr);
    WGPURequestAdapterOptions opts = WGPU_REQUEST_ADAPTER_OPTIONS_INIT;
    WGPURequestAdapterCallbackInfo cb = WGPU_REQUEST_ADAPTER_CALLBACK_INFO_INIT;
    cb.mode = WGPUCallbackMode_AllowSpontaneous;
    cb.callback = &onAdapter;
    wgpuInstanceRequestAdapter(g->instance, &opts, cb);
    return 0; // the rest happens in callbacks and the animation-frame loop
}

} // namespace plr::platform
