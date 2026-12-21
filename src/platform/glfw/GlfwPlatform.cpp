#include <GL/glew.h> // must precede GLFW

#include "plr/platform/App.h"
#include "plr/platform/Capture.h"
#include "plr/rhi/Device.h"

#include "../../rhi/opengl/GLDevice.h"

#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include "GlfwInput.h"
#include "plr/ui/Gui.h"

#include <GLFW/glfw3.h>

#include <cstdio>
#include <cstring>
#include <vector>

namespace plr::platform {

namespace {

// Writes this frame as PAM, top row first: the texture the scene viewport showed, or, for apps
// without one, the whole window (back buffer, before the swap; it includes the ImGui panels).
bool captureFrame(rhi::Device& device, const std::string& path) {
    std::vector<std::byte> pixels;
    uint32_t w = 0, h = 0;
    if (const rhi::Texture* scene = ui::lastSceneTexture()) {
        w = scene->desc().width;
        h = scene->desc().height;
        bool done = false;
        device.readTextureAsync(const_cast<rhi::Texture&>(*scene), [&](std::span<const std::byte> px) {
            pixels.assign(px.begin(), px.end());
            done = true;
        });
        for (int i = 0; i < 100 && !done; ++i) device.poll();
    } else {
        GLint viewport[4];
        glGetIntegerv(GL_VIEWPORT, viewport);
        w = uint32_t(viewport[2]);
        h = uint32_t(viewport[3]);
        pixels.resize(size_t(w) * h * 4);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glReadBuffer(GL_BACK);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, GLsizei(w), GLsizei(h), GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        // The window has no alpha the app controls; make the image opaque.
        for (size_t i = 3; i < pixels.size(); i += 4) pixels[i] = std::byte{255};
    }
    if (pixels.empty() || pixels.size() != size_t(w) * h * 4) {
        std::fprintf(stderr, "capture: readback failed\n");
        return false;
    }
    // OpenGL reads back the bottom row first.
    const size_t row = size_t(w) * 4;
    std::vector<std::byte> tmp(row);
    for (uint32_t y = 0; y < h / 2; ++y) {
        std::memcpy(tmp.data(), &pixels[y * row], row);
        std::memcpy(&pixels[y * row], &pixels[(h - 1 - y) * row], row);
        std::memcpy(&pixels[(h - 1 - y) * row], tmp.data(), row);
    }
    if (!writePam(path, pixels, w, h)) {
        std::fprintf(stderr, "capture: could not write %s\n", path.c_str());
        return false;
    }
    std::printf("capture: frame written to %s (%ux%u)\n", path.c_str(), w, h);
    return true;
}

} // namespace

int run(const AppConfig& config, std::unique_ptr<App> app) {
    glfwSetErrorCallback([](int code, const char* desc) {
        std::fprintf(stderr, "GLFW error %d: %s\n", code, desc);
    });
    if (!glfwInit()) return 1;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    GLFWwindow* window = glfwCreateWindow(static_cast<int>(config.width),
                                          static_cast<int>(config.height), config.title.c_str(),
                                          nullptr, nullptr);
    if (!window) {
        std::fprintf(stderr, "failed to create an OpenGL 4.3 window\n");
        glfwTerminate();
        return 1;
    }
    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);
    glewExperimental = GL_TRUE;
    if (glewInit() != GLEW_OK) return 1;

    WindowState state;
    state.app = app.get();
    installInputCallbacks(window, state);
    glfwSetFramebufferSizeCallback(window, [](GLFWwindow* w, int width, int height) {
        glViewport(0, 0, width, height);
        static_cast<WindowState*>(glfwGetWindowUserPointer(w))
            ->app->onResize(static_cast<uint32_t>(width), static_cast<uint32_t>(height));
    });

    // Installed after our callbacks so ImGui chains them.
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_NavEnableKeyboard;
    ImGui::StyleColorsDark();
    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 430");

    auto device = rhi::gl::createDevice();
    app->onInit(*device);
    int fbw, fbh;
    glfwGetFramebufferSize(window, &fbw, &fbh);
    glViewport(0, 0, fbw, fbh);
    app->onResize(static_cast<uint32_t>(fbw), static_cast<uint32_t>(fbh));

    const CaptureSettings capture = CaptureSettings::fromEnvironment();
    uint64_t frame = 0;
    int exitCode = 0;

    double last = glfwGetTime();
    while (!glfwWindowShouldClose(window)) {
        ++frame;
        glfwPollEvents();
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        ui::dockspace();
        app->onGui();

        const double now = glfwGetTime();
        app->onUpdate(capture.fixedDt ? *capture.fixedDt : static_cast<float>(now - last), state.input);
        last = now;
        // ImGui windows are drawn on top of whatever is in the default framebuffer.
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glClearColor(0.06f, 0.06f, 0.07f, 1.f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        app->onRender();
        device->poll();

        ImGui::Render();
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        state.input.endFrame();

        if (capture.captureFrame != 0 && frame == capture.captureFrame) {
            exitCode = captureFrame(*device, capture.capturePath) ? 0 : 1;
            break;
        }
        glfwSwapBuffers(window);
    }
    app->onShutdown();
    app.reset();
    device.reset();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();
    return exitCode;
}

} // namespace plr::platform
