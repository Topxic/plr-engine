#pragma once

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <span>

namespace plr::platform {

/// What lies under a finger when it goes down.
enum class TouchTarget : uint8_t {
    Scene,  // the 3D view: drags move the camera
    Panel,  // user interface: taps press, sideways drags move sliders, vertical drags scroll
    Handle, // something in the scene that is dragged itself (a gizmo)
};

/// Turns raw touches into what an app needs: camera movement, or the pointer of a one-button
/// mouse for the user interface. Knows nothing about a browser or ImGui, so it is tested headless.
class TouchGestures {
public:
    struct Frame {
        /// Position for the user interface, valid if `hasPointer`; without a finger there is none.
        glm::vec2 pointer{0};
        bool hasPointer = false, pressed = false;
        /// Camera: one-finger drag in pixels, and the factor by which two fingers moved apart.
        glm::vec2 drag{0};
        float zoom = 1;
        /// Vertical drag on a panel, in pixels.
        float scroll = 0;
    };

    /// Without gestures: the first finger presses at once, wherever it is, and the pointer follows it.
    void setDirect(bool direct) { direct_ = direct; }

    /// Call for every touch event, with all fingers that are down after it.
    void setTouches(std::span<const glm::vec2> fingers);

    /// Call once per frame. `target` tells what is at a position; it is asked one frame after the
    /// pointer moved there, so hover states (a gizmo under the finger) are up to date.
    Frame update(float dt, const std::function<TouchTarget(glm::vec2)>& target);

private:
    enum class State : uint8_t { Idle, Undecided, Press, Look, Scroll, Pinch, TapDown, TapUp, Ignore };

    Frame updateDirect();

    State state_ = State::Idle;
    bool direct_ = false;
    int fingers_ = 0;
    bool started_ = false; // a first finger went down since the last gesture began
    glm::vec2 a_{0}, b_{0}, start_{0}, last_{0};
    float held_ = 0, lastDistance_ = 0;
    int frames_ = 0;
};

} // namespace plr::platform
