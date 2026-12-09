#include <GL/glew.h> // must precede GLFW

#include "plr/platform/App.h"
#include "plr/rhi/Device.h"

#include "../../rhi/opengl/GLDevice.h"

#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include "GlfwInput.h"
#include "plr/ui/Gui.h"

#include <GLFW/glfw3.h>

#include <cstdio>

namespace plr::platform {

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

    double last = glfwGetTime();
    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        ui::dockspace();
        app->onGui();

        const double now = glfwGetTime();
        app->onUpdate(static_cast<float>(now - last), state.input);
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
    return 0;
}

} // namespace plr::platform
