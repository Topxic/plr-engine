#include "plr/platform/Input.h"

namespace plr::platform {

std::string_view toString(Key key) {
    static constexpr std::string_view letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    static constexpr std::string_view digits = "0123456789";
    const int k = static_cast<int>(key);
    const int a = static_cast<int>(Key::A), n0 = static_cast<int>(Key::Num0);
    if (k >= a && k < a + 26) return letters.substr(k - a, 1);
    if (k >= n0 && k < n0 + 10) return digits.substr(k - n0, 1);
    switch (key) {
    case Key::Space: return "Space";
    case Key::Escape: return "Escape";
    case Key::Enter: return "Enter";
    case Key::Tab: return "Tab";
    case Key::LeftShift: return "LeftShift";
    case Key::LeftControl: return "LeftControl";
    case Key::LeftAlt: return "LeftAlt";
    case Key::Left: return "Left";
    case Key::Right: return "Right";
    case Key::Up: return "Up";
    case Key::Down: return "Down";
    default: return "Unknown";
    }
}

void InputState::setKey(Key key, bool down) {
    const int k = static_cast<int>(key);
    if (k <= 0 || k >= kKeys) return;
    if (down && !keyDown_[k]) keyPressed_[k] = true;
    if (!down && keyDown_[k]) keyReleased_[k] = true;
    keyDown_[k] = down;
}

void InputState::setMouseButton(MouseButton button, bool down) {
    const int b = static_cast<int>(button);
    if (b >= kButtons) return;
    if (down && !btnDown_[b]) btnPressed_[b] = true;
    btnDown_[b] = down;
}

void InputState::setMousePosition(float x, float y) {
    mouseX_ = x;
    mouseY_ = y;
}

bool InputState::isDown(Key key) const { return keyDown_[static_cast<int>(key)]; }
bool InputState::wasPressed(Key key) const { return keyPressed_[static_cast<int>(key)]; }
bool InputState::wasReleased(Key key) const { return keyReleased_[static_cast<int>(key)]; }
bool InputState::isDown(MouseButton b) const { return btnDown_[static_cast<int>(b)]; }
bool InputState::wasPressed(MouseButton b) const { return btnPressed_[static_cast<int>(b)]; }

void InputState::endFrame() {
    for (auto& v : keyPressed_) v = false;
    for (auto& v : keyReleased_) v = false;
    for (auto& v : btnPressed_) v = false;
    prevMouseX_ = mouseX_;
    prevMouseY_ = mouseY_;
    scroll_ = 0;
    touchDragX_ = touchDragY_ = 0;
    touchZoom_ = 1;
}

} // namespace plr::platform
