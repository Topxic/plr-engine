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
#include "plr/ui/TextField.h"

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
#include <string>
#include <utility>
#include <vector>

namespace plr::rhi::webgpu {
void uncapturedErrorCallback(WGPUDevice const*, WGPUErrorType, WGPUStringView, void*, void*);
}

EM_JS_DEPS(plr_web, "$UTF8ToString,$stringToUTF8,$lengthBytesUTF8");

// clang-format off
/// The browser shows its on-screen keyboard only for an element of its own that gets the focus
/// while a touch is handled. So there is an invisible one, which is focused by a tap on a text
/// field (see plr_js_listen_for_touches) and passes on what is typed.
EM_JS(void, plr_js_create_keyboard, (), {
    const input = document.createElement('input');
    input.type = 'text';
    input.tabIndex = -1;
    input.autocomplete = 'off';
    input.spellcheck = false;
    input.setAttribute('autocapitalize', 'none');
    input.setAttribute('autocorrect', 'off');
    input.setAttribute('enterkeyhint', 'done');
    input.setAttribute('aria-label', 'Text');
    // Safari zooms in on text below 16 pixels.
    input.style.cssText = 'position:fixed;left:0;top:0;width:1px;height:1px;padding:0;border:0;opacity:0;' +
                          'font-size:16px;pointer-events:none';
    document.body.append(input);
    const keyboard = globalThis.plrKeyboard = {input, typed: false, entered: false, closed: false, start: 0, end: 0};
    input.addEventListener('input', () => { keyboard.typed = true; });
    input.addEventListener('blur', () => { keyboard.closed = true; });
    // Not for the GLFW port, or everything would be typed twice.
    for (const type of ['keydown', 'keyup', 'keypress', 'cut', 'copy', 'paste'])
        input.addEventListener(type, (e) => {
            e.stopPropagation();
            if (type !== 'keydown' || e.key !== 'Enter' || e.isComposing) return;
            e.preventDefault();
            keyboard.entered = true;
        });
})
EM_JS(int, plr_js_keyboard_open, (), { return document.activeElement === plrKeyboard.input ? 1 : 0; })
EM_JS(void, plr_js_close_keyboard, (), { plrKeyboard.input.blur(); })
/// Copies the text if it was edited or the selection changed since the last call. `selection` gets how
/// many bytes are before the cursor and before the other end of the selection.
EM_JS(int, plr_js_typed, (char* text, int size, int* selection), {
    const {input} = plrKeyboard;
    const moved = document.activeElement === input && 
        (input.selectionStart !== plrKeyboard.start || input.selectionEnd !== plrKeyboard.end);
    if (!plrKeyboard.typed && !moved) return 0;
    plrKeyboard.typed = false;
    plrKeyboard.start = input.selectionStart;
    plrKeyboard.end = input.selectionEnd;
    stringToUTF8(input.value, text, size);
    const ends = [input.selectionEnd, input.selectionStart];
    if (input.selectionDirection === 'backward') ends.reverse();
    ends.forEach((end, i) => { HEAP32[(selection >> 2) + i] = lengthBytesUTF8(input.value.slice(0, end)); });
    return 1;
})
EM_JS(int, plr_js_entered, (), {
    const entered = plrKeyboard.entered;
    plrKeyboard.entered = false;
    return entered ? 1 : 0;
})
EM_JS(int, plr_js_keyboard_closed, (), {
    const closed = plrKeyboard.closed;
    plrKeyboard.closed = false;
    return closed ? 1 : 0;
})
/// The text to edit with the cursor behind `before` bytes and the selection up to `anchor`, and where it is, so that the browser
/// keeps that place visible.
EM_JS(void, plr_js_edit, (const char* selector, const char* text, int before, int anchor, float x, float y, float width, float height), {
    const box = document.querySelector(UTF8ToString(selector)).getBoundingClientRect();
    const input = plrKeyboard.input;
    const value = UTF8ToString(text);
    if (input.value !== value) input.value = value;
    const [cursor, other] = [before, anchor].map((n) => n > 0 ? UTF8ToString(text, n).length : 0);
    const start = plrKeyboard.start = Math.min(cursor, other);
    const end = plrKeyboard.end = Math.max(cursor, other);
    if (input.selectionStart !== start || input.selectionEnd !== end)
        input.setSelectionRange(start, end, cursor < other ? 'backward' : 'forward');
    input.style.left = box.left + x + 'px';
    input.style.top = box.top + y + 'px';
    input.style.width = width + 'px';
    input.style.height = height + 'px';
})

/// The part of the canvas that the on-screen keyboard leaves visible, from top to bottom. Most
/// browsers put the keyboard over the page without telling a frame in it, so ask the outermost page.
EM_JS(void, plr_js_visible, (const char* selector, float* range), {
    const box = document.querySelector(UTF8ToString(selector)).getBoundingClientRect();
    let page = window;
    let top = box.top;
    try {
        for (; page.frameElement; page = page.parent)
            top += page.frameElement.getBoundingClientRect().top + page.frameElement.clientTop;
    } catch {} // a page of another origin
    const view = page.visualViewport;
    HEAPF32[range >> 2] = view ? view.offsetTop - top : 0;
    HEAPF32[(range >> 2) + 1] = view ? view.offsetTop + view.height - top : box.height;
})
/// For the page around the demo: whether keys go to a text field, where Escape only ends the typing.
EM_JS(void, plr_js_set_typing, (int typing), { globalThis.plrTyping = !!typing; })

/// The GLFW port turns the first finger into the left mouse button, which would press buttons
/// when scrolling a panel and never turn the camera. These listeners come first and keep the
/// touches from it; TouchGestures decides what they mean.
EM_JS(void, plr_js_listen_for_touches, (const char* selector), {
    const canvas = document.querySelector(UTF8ToString(selector));
    let tap = null; // where a single finger went down, until it moves
    const listener = (e) => {
        if (e.target !== canvas) return;
        e.preventDefault();
        e.stopImmediatePropagation();
        const box = canvas.getBoundingClientRect();
        const x = (touch) => touch ? touch.clientX - box.left : 0;
        const y = (touch) => touch ? touch.clientY - box.top : 0;
        const down = e.targetTouches;
        const input = plrKeyboard.input;
        if (e.type === 'touchstart') {
            // An open on-screen keyboard stays: the finger may be on its way to a suggestion.
            if (document.activeElement !== input) canvas.focus({preventScroll: true});
            tap = down.length === 1 ? [x(down[0]), y(down[0])] : null;
        } else if (e.type === 'touchmove') {
            if (tap && Math.hypot(x(down[0]) - tap[0], y(down[0]) - tap[1]) > 10) tap = null;
        } else if (e.type === 'touchend' && tap && _plr_web_text_field_at(tap[0], tap[1])) {
            input.style.left = box.left + tap[0] + 'px';
            input.style.top = box.top + tap[1] + 'px';
            input.focus();
        }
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
    bool keyboard = false;           // the on-screen keyboard was open in the last frame
    std::string keyboardText;        // what it edits
    size_t keyboardCursor = 0, keyboardAnchor = 0;
    glm::vec2 keyboardAt{0};
    float keyboardIdle = 0;          // seconds without a text field that uses it
    bool enterNext = false;          // Enter, once the text before it has arrived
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

/// Gives what was typed on the on-screen keyboard to the active text field. Before ImGui::NewFrame.
void readKeyboard(Web& w) {
    if (std::exchange(w.enterNext, false)) {
        ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, true);
        ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, false);
    }
    char text[1024];
    int selection[2];
    if (plr_js_typed(text, sizeof text, selection)) {
        w.keyboardCursor = size_t(selection[0]), w.keyboardAnchor = size_t(selection[1]);
        ui::typeText(w.keyboardText = text, w.keyboardCursor, w.keyboardAnchor);
    }
    if (plr_js_entered()) w.enterNext = true;
    if (plr_js_keyboard_closed()) ui::leaveTextField();
}

/// Tells the on-screen keyboard what the app has made of the text. After App::onGui.
void updateKeyboard(Web& w, float dt) {
    const bool opened = !w.keyboard;
    w.keyboard = plr_js_keyboard_open();
    const auto& field = ui::activeTextField();
    plr_js_set_typing(field.active);
    ui::OnScreenKeyboard keyboard{w.keyboard};
    if (w.keyboard) {
        float visible[2];
        plr_js_visible(w.config.canvasSelector.c_str(), visible);
        keyboard.top = visible[0], keyboard.bottom = visible[1];
    }
    ui::setOnScreenKeyboard(keyboard);
    if (!w.keyboard) return;
    if (opened) w.keyboardIdle = 0;
    if (!field.active) {
        // The field takes a few frames to become active, and is left for a moment when the finger
        // chooses a suggestion.
        w.keyboardIdle += std::min(dt, 0.1f);
        if (w.keyboardIdle > 0.6f) plr_js_close_keyboard();
        return;
    }
    if (!opened && w.keyboardIdle == 0 && field.text == w.keyboardText && field.cursor == w.keyboardCursor &&
        field.anchor == w.keyboardAnchor && field.min == w.keyboardAt)
        return;
    w.keyboardIdle = 0;
    w.keyboardText = field.text;
    w.keyboardCursor = field.cursor, w.keyboardAnchor = field.anchor;
    w.keyboardAt = field.min;
    const glm::vec2 size = field.max - field.min;
    plr_js_edit(w.config.canvasSelector.c_str(), field.text.c_str(), int(field.cursor), int(field.anchor),
                field.min.x, field.min.y, size.x, size.y);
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
    readKeyboard(w);
    ImGui::NewFrame();
    ui::touchScroll(scroll);
    ui::dockspace();
    w.app->onGui();
    updateKeyboard(w, float(now - w.last));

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
/// Whether a tap there opens the on-screen keyboard.
EMSCRIPTEN_KEEPALIVE int plr_web_text_field_at(float x, float y) {
    return ImGui::GetCurrentContext() && ui::textFieldAt({x, y});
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
    plr_js_create_keyboard();
    g->touch.setDirect(config.touchIsMouse);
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
