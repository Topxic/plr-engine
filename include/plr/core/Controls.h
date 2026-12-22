#pragma once

#include "plr/core/Camera.h"
#include "plr/platform/Input.h"

namespace plr::core {

class Controls {
public:
    Controls(float lookAroundSpeed, glm::vec3 worldUp)
        : lookAroundSpeed_(lookAroundSpeed), worldUp_(glm::normalize(worldUp)) {}
    virtual ~Controls() = default;

    /// Camera only moves while this button is held, so a canvas embedded in a web page does not
    /// swallow the cursor. The old EasyOpenGL controls always tracked the mouse.
    void setLookButton(platform::MouseButton b) { lookButton_ = b; }
    void setLookAroundSpeed(float v) { lookAroundSpeed_ = v; }
    /// Ignored for (near) zero vectors.
    void setWorldUp(glm::vec3 up) {
        if (glm::length(up) > 1e-4f) worldUp_ = glm::normalize(up);
    }
    glm::vec3 worldUp() const { return worldUp_; }

    virtual void update(Camera& camera, const platform::InputState& input, float dt) = 0;

protected:
    float lookAroundSpeed_;
    glm::vec3 worldUp_;
    platform::MouseButton lookButton_ = platform::MouseButton::Right;
};

/// Fly camera: WASD + E/C (up/down), mouse look, scroll changes speed (units per second).
/// Touch: one finger looks, a pinch moves forward and back.
class FreeControls : public Controls {
public:
    FreeControls(float lookAroundSpeed, float movementSpeed, glm::vec3 worldUp = {0, 0, 1})
        : Controls(lookAroundSpeed, worldUp), movementSpeed_(movementSpeed) {}
    void update(Camera& camera, const platform::InputState& input, float dt) override;
    float movementSpeed() const { return movementSpeed_; }

private:
    float movementSpeed_;
};

/// Orbits `center`; scroll zooms (Shift = double speed). Touch: one finger orbits, a pinch zooms.
class OrbitalControls : public Controls {
public:
    OrbitalControls(float lookAroundSpeed, float zoomSpeed, glm::vec3 center,
                    glm::vec3 worldUp = {0, 0, 1})
        : Controls(lookAroundSpeed, worldUp), zoomSpeed_(zoomSpeed), center_(center) {}
    void update(Camera& camera, const platform::InputState& input, float dt) override;
    void setCenter(glm::vec3 center) { center_ = center; }
    glm::vec3 center() const { return center_; }
    void setRadiusLimits(float minRadius, float maxRadius) {
        minRadius_ = minRadius, maxRadius_ = maxRadius;
    }

private:
    float zoomSpeed_;
    glm::vec3 center_;
    float minRadius_ = 0.01f, maxRadius_ = 1e6f;
};

} // namespace plr::core
