#pragma once

// Input glue shared by the desktop (GLFW) and web (emscripten GLFW port) platforms.
#include "darling/platform/App.h"

#include <GLFW/glfw3.h>
#include <imgui.h>

namespace darling::platform {
namespace {

Key translateKey(int k) {
    if (k >= GLFW_KEY_A && k <= GLFW_KEY_Z)
        return static_cast<Key>(static_cast<int>(Key::A) + (k - GLFW_KEY_A));
    if (k >= GLFW_KEY_0 && k <= GLFW_KEY_9)
        return static_cast<Key>(static_cast<int>(Key::Num0) + (k - GLFW_KEY_0));
    if (k >= GLFW_KEY_F1 && k <= GLFW_KEY_F12)
        return static_cast<Key>(static_cast<int>(Key::F1) + (k - GLFW_KEY_F1));
    switch (k) {
    case GLFW_KEY_SPACE: return Key::Space;
    case GLFW_KEY_ESCAPE: return Key::Escape;
    case GLFW_KEY_ENTER: return Key::Enter;
    case GLFW_KEY_TAB: return Key::Tab;
    case GLFW_KEY_LEFT_SHIFT: return Key::LeftShift;
    case GLFW_KEY_LEFT_CONTROL: return Key::LeftControl;
    case GLFW_KEY_LEFT_ALT: return Key::LeftAlt;
    case GLFW_KEY_LEFT: return Key::Left;
    case GLFW_KEY_RIGHT: return Key::Right;
    case GLFW_KEY_UP: return Key::Up;
    case GLFW_KEY_DOWN: return Key::Down;
    default: return Key::Unknown;
    }
}

struct WindowState {
    InputState input;
    App* app = nullptr;
};


/// Installs key/mouse/scroll callbacks that feed `state.input`. Input that ImGui wants (text
/// fields, panels) is not forwarded. Call before ImGui's GLFW backend so it chains these.
inline void installInputCallbacks(GLFWwindow* window, WindowState& state) {
    glfwSetWindowUserPointer(window, &state);
    glfwSetKeyCallback(window, [](GLFWwindow* w, int key, int, int action, int) {
        if (action == GLFW_REPEAT || (ImGui::GetIO().WantCaptureKeyboard && action == GLFW_PRESS))
            return;
        static_cast<WindowState*>(glfwGetWindowUserPointer(w))
            ->input.setKey(translateKey(key), action == GLFW_PRESS);
    });
    glfwSetMouseButtonCallback(window, [](GLFWwindow* w, int button, int action, int) {
        if (button > GLFW_MOUSE_BUTTON_MIDDLE) return;
        // Releases always pass so a button is never stuck down after the cursor enters a panel.
        if (ImGui::GetIO().WantCaptureMouse && action == GLFW_PRESS) return;
        static constexpr MouseButton map[] = {MouseButton::Left, MouseButton::Right,
                                              MouseButton::Middle};
        static_cast<WindowState*>(glfwGetWindowUserPointer(w))
            ->input.setMouseButton(map[button], action == GLFW_PRESS);
    });
    glfwSetCursorPosCallback(window, [](GLFWwindow* w, double x, double y) {
        static_cast<WindowState*>(glfwGetWindowUserPointer(w))
            ->input.setMousePosition(static_cast<float>(x), static_cast<float>(y));
    });
    glfwSetScrollCallback(window, [](GLFWwindow* w, double, double dy) {
        if (ImGui::GetIO().WantCaptureMouse) return;
        static_cast<WindowState*>(glfwGetWindowUserPointer(w))->input.addScroll(
            static_cast<float>(dy));
    });
}

} // namespace
} // namespace darling::platform
