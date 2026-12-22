#pragma once

#include <cstdint>
#include <string_view>

namespace plr::platform {

/// Engine-owned key codes, so the GLFW and web platforms feed the same API.
enum class Key : uint16_t {
    Unknown,
    A, B, C, D, E, F, G, H, I, J, K, L, M, N, O, P, Q, R, S, T, U, V, W, X, Y, Z,
    Num0, Num1, Num2, Num3, Num4, Num5, Num6, Num7, Num8, Num9,
    Space, Escape, Enter, Tab, LeftShift, LeftControl, LeftAlt,
    Left, Right, Up, Down,
    F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12,
    Count
};

enum class MouseButton : uint8_t { Left, Right, Middle, Count };

std::string_view toString(Key key);

/// Per-frame pressed/released state, as the old EasyOpenGL Keyboard/Mouse offered.
/// The platform fills it from window events; apps read it in App::onUpdate. "Pressed" and
/// "released" are true only in the frame where the change happened. Mouse positions are window
/// coordinates with the origin at the top left; scroll accumulates the frame's wheel steps.
class InputState {
public:
    void setKey(Key key, bool down);
    void setMouseButton(MouseButton button, bool down);
    void setMousePosition(float x, float y);
    void addScroll(float dy) { scroll_ += dy; }
    void addTouchDrag(float dx, float dy) { touchDragX_ += dx, touchDragY_ += dy; }
    void addTouchZoom(float factor) { touchZoom_ *= factor; }

    bool isDown(Key key) const;
    bool wasPressed(Key key) const;
    bool wasReleased(Key key) const;
    bool isDown(MouseButton button) const;
    bool wasPressed(MouseButton button) const;
    float mouseX() const { return mouseX_; }
    float mouseY() const { return mouseY_; }
    float mouseDeltaX() const { return mouseX_ - prevMouseX_; }
    float mouseDeltaY() const { return mouseY_ - prevMouseY_; }
    float scroll() const { return scroll_; }
    /// One finger dragged over the scene, in pixels; the camera controls treat it like a mouse look.
    float touchDragX() const { return touchDragX_; }
    float touchDragY() const { return touchDragY_; }
    /// How far two fingers moved apart in this frame: 1 = not at all, 2 = twice the distance.
    float touchZoom() const { return touchZoom_; }

    /// Call once at the end of each frame to reset edge-triggered state.
    void endFrame();

private:
    static constexpr int kKeys = static_cast<int>(Key::Count);
    static constexpr int kButtons = static_cast<int>(MouseButton::Count);
    bool keyDown_[kKeys]{}, keyPressed_[kKeys]{}, keyReleased_[kKeys]{};
    bool btnDown_[kButtons]{}, btnPressed_[kButtons]{};
    float mouseX_ = 0, mouseY_ = 0, prevMouseX_ = 0, prevMouseY_ = 0, scroll_ = 0;
    float touchDragX_ = 0, touchDragY_ = 0, touchZoom_ = 1;
};

} // namespace plr::platform
