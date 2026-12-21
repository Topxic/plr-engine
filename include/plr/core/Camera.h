#pragma once

#include <glm/glm.hpp>

namespace plr::core {

/// Backend-independent camera (eye/center/up). Z-up by default, as in the showcases.
class Camera {
public:
    Camera(glm::vec3 eye, glm::vec3 center, glm::vec3 up = {0, 0, 1});
    virtual ~Camera() = default;

    glm::vec3 eye() const { return eye_; }
    glm::vec3 center() const { return center_; }
    glm::vec3 up() const { return up_; }
    float nearPlane() const { return near_; }
    float farPlane() const { return far_; }
    float fovDegrees() const { return fov_; }

    void setEye(glm::vec3 v) { eye_ = v; }
    void setCenter(glm::vec3 v) { center_ = v; }
    void setUp(glm::vec3 v) { up_ = glm::normalize(v); }
    void setNearFar(float n, float f) { near_ = n, far_ = f; }
    void setFovDegrees(float v) { fov_ = v; }

    /// Radians. Refuses rotations that would flip the camera over the up vector.
    void rotate(float yaw, float pitch, float roll);

    /// World to view space (glm::lookAt of eye, center, up).
    glm::mat4 viewMatrix() const;

protected:
    glm::vec3 eye_, center_, up_;
    float near_ = 0.01f, far_ = 1000.0f, fov_ = 60.0f;
};

class PerspectiveCamera : public Camera {
public:
    using Camera::Camera;
    /// Perspective projection with fovDegrees() vertically. Depth range follows the backend:
    /// -1..1 on OpenGL, 0..1 on WebGPU (GLM_FORCE_DEPTH_ZERO_TO_ONE in web builds).
    glm::mat4 projectionMatrix(float aspectRatio) const;
};

class OrthographicCamera : public Camera {
public:
    OrthographicCamera(glm::vec3 eye, glm::vec3 center, float left, float right, float bottom,
                       float top, glm::vec3 up = {0, 0, 1})
        : Camera(eye, center, up), left_(left), right_(right), bottom_(bottom), top_(top) {}
    glm::mat4 projectionMatrix() const;

private:
    float left_, right_, bottom_, top_;
};

} // namespace plr::core
