#include "darling/core/Camera.h"

#include <glm/gtc/matrix_transform.hpp>

namespace darling::core {

Camera::Camera(glm::vec3 eye, glm::vec3 center, glm::vec3 up)
    : eye_(eye), center_(center), up_(glm::normalize(up)) {}

glm::mat4 Camera::viewMatrix() const { return glm::lookAt(eye_, center_, up_); }

void Camera::rotate(float yaw, float pitch, float roll) {
    const glm::vec3 dir = glm::normalize(center_ - eye_);
    glm::mat4 rot = glm::rotate(glm::mat4(1), yaw, up_);
    rot = glm::rotate(rot, pitch, glm::cross(dir, up_));
    rot = glm::rotate(rot, roll, dir);
    const glm::vec3 rotated = glm::normalize(glm::vec3(rot * glm::vec4(dir, 0)));
    if (std::abs(glm::dot(rotated, up_)) < 0.99f) center_ = eye_ + rotated;
}

glm::mat4 PerspectiveCamera::projectionMatrix(float aspect) const {
    return glm::perspective(glm::radians(fov_), aspect, near_, far_);
}

glm::mat4 OrthographicCamera::projectionMatrix() const {
    return glm::ortho(left_, right_, bottom_, top_, near_, far_);
}

} // namespace darling::core
