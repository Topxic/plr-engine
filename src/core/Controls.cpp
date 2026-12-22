#include "plr/core/Controls.h"

#include <glm/gtc/constants.hpp>

#include <cmath>

namespace plr::core {
using platform::Key;

void FreeControls::update(Camera& camera, const platform::InputState& in, float dt) {
    if (in.isDown(lookButton_))
        camera.rotate(-in.mouseDeltaX() * lookAroundSpeed_, -in.mouseDeltaY() * lookAroundSpeed_,
                      0.0f);
    if (in.touchDragX() != 0 || in.touchDragY() != 0)
        camera.rotate(-in.touchDragX() * lookAroundSpeed_, -in.touchDragY() * lookAroundSpeed_, 0.0f);

    movementSpeed_ = glm::max(0.0f, movementSpeed_ + 0.5f * in.scroll());

    const glm::vec3 eye = camera.eye();
    const glm::vec3 dir = glm::normalize(camera.center() - eye);
    const glm::vec3 right = glm::normalize(glm::cross(dir, worldUp_));
    glm::vec3 move(0);
    if (in.isDown(Key::W)) move += dir;
    if (in.isDown(Key::S)) move -= dir;
    if (in.isDown(Key::A)) move -= right;
    if (in.isDown(Key::D)) move += right;
    if (in.isDown(Key::E)) move += worldUp_;
    if (in.isDown(Key::C)) move -= worldUp_;
    // Diagonal movement must not be faster.
    if (glm::length(move) > 0) move = glm::normalize(move);

    // Without keys, a pinch is the way forward: one second of movement per doubled distance.
    const glm::vec3 pinch = dir * (movementSpeed_ * std::log2(in.touchZoom()));
    const glm::vec3 newEye = eye + move * movementSpeed_ * dt + pinch;
    camera.setEye(newEye);
    camera.setCenter(newEye + dir);
    camera.setUp(worldUp_);
}

namespace {

/// Orthonormal frame whose third axis is the world up vector, so the orbit works for any up
/// direction (the showcases use both Z-up and Y-up).
struct UpFrame {
    glm::vec3 x, y, z;
    explicit UpFrame(glm::vec3 up) : z(glm::normalize(up)) {
        const glm::vec3 helper = std::abs(z.x) < 0.9f ? glm::vec3(1, 0, 0) : glm::vec3(0, 1, 0);
        x = glm::normalize(glm::cross(helper, z));
        y = glm::cross(z, x);
    }
    glm::vec3 toLocal(glm::vec3 v) const { return {glm::dot(v, x), glm::dot(v, y), glm::dot(v, z)}; }
    glm::vec3 toWorld(glm::vec3 v) const { return v.x * x + v.y * y + v.z * z; }
};

// Azimuth around the up axis, elevation from +up, radius.
glm::vec3 cartesianToPolar(glm::vec3 c) {
    const float r = glm::length(c);
    if (r == 0.0f) return glm::vec3(0.0f);
    return {std::atan2(c.y, c.x), std::acos(c.z / r), r};
}
glm::vec3 polarToCartesian(glm::vec3 p) {
    return {p.z * std::sin(p.y) * std::cos(p.x), p.z * std::sin(p.y) * std::sin(p.x),
            p.z * std::cos(p.y)};
}
} // namespace

void OrbitalControls::update(Camera& camera, const platform::InputState& in, float) {
    const UpFrame frame(worldUp_);
    glm::vec3 polar = cartesianToPolar(frame.toLocal(camera.eye() - center_));
    if (in.isDown(lookButton_)) {
        polar.x += in.mouseDeltaX() * lookAroundSpeed_;
        polar.y += in.mouseDeltaY() * lookAroundSpeed_;
    }
    polar.x += in.touchDragX() * lookAroundSpeed_;
    polar.y += in.touchDragY() * lookAroundSpeed_;
    polar.z /= in.touchZoom();
    polar.z -= in.scroll() * (in.isDown(Key::LeftShift) ? 2.0f : 1.0f) * zoomSpeed_;
    polar.z = glm::clamp(polar.z, minRadius_, maxRadius_);
    // Keep away from the poles so the up vector never flips.
    polar.y = glm::clamp(polar.y, 0.1f, glm::pi<float>() - 0.1f);

    const glm::vec3 eye = center_ + frame.toWorld(polarToCartesian(polar));
    const glm::vec3 dir = glm::normalize(center_ - eye);
    camera.setEye(eye);
    camera.setCenter(center_);
    camera.setUp(glm::cross(glm::cross(dir, worldUp_), dir));
}

} // namespace plr::core
