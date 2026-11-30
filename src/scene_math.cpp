#include "scene_math.hpp"

#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/matrix.hpp>
#include <glm/trigonometric.hpp>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace renderlab {

glm::mat4 Transform::model() const {
    for (int axis = 0; axis < 3; ++axis) {
        if (!std::isfinite(translation[axis]) || !std::isfinite(rotationDegrees[axis]) ||
            !(scale[axis] >= 1.0e-4f && scale[axis] <= 1.0e4f)) {
            throw std::invalid_argument("Transform requires finite TR and each scale in [0.0001, 10000]");
        }
    }
    glm::mat4 m = glm::translate(glm::mat4(1.0f), translation);
    auto angle = [&](int axis) { return glm::radians(std::remainder(rotationDegrees[axis], 360.0f)); };
    m = glm::rotate(m, angle(2), {0, 0, 1});
    m = glm::rotate(m, angle(1), {0, 1, 0});
    m = glm::rotate(m, angle(0), {1, 0, 0});
    return glm::scale(m, scale);
}

glm::mat3 Transform::normalMatrix() const {
    return glm::transpose(glm::inverse(glm::mat3(model())));
}

glm::vec3 OrbitCamera::position() const {
    const float yaw = glm::radians(yaw_);
    const float pitch = glm::radians(pitch_);
    const glm::vec3 offset{std::cos(pitch) * std::sin(yaw), std::sin(pitch),
                           std::cos(pitch) * std::cos(yaw)};
    return target() + distance_ * offset;
}

glm::mat4 OrbitCamera::view() const {
    return glm::lookAtRH(position(), target(), {0, 1, 0});
}

glm::mat4 OrbitCamera::projection(int width, int height) const {
    if (width <= 0 || height <= 0) {
        throw std::invalid_argument("Projection requires positive framebuffer dimensions");
    }
    const float aspect = static_cast<float>(width) / static_cast<float>(height);
    return glm::perspectiveRH_NO(glm::radians(fovDegrees()), aspect, nearPlane(), farPlane());
}

void OrbitCamera::orbit(float yawDeltaDegrees, float pitchDeltaDegrees) {
    if (!std::isfinite(yawDeltaDegrees) || !std::isfinite(pitchDeltaDegrees)) {
        throw std::invalid_argument("Orbit deltas must be finite");
    }
    yaw_ = std::remainder(yaw_ + std::remainder(yawDeltaDegrees, 360.0f), 360.0f);
    pitch_ = std::clamp(pitch_ + pitchDeltaDegrees, -85.0f, 85.0f);
}

void OrbitCamera::zoom(float scroll) {
    if (!std::isfinite(scroll)) throw std::invalid_argument("Scroll must be finite");
    // Bound the exponent before evaluating it, including for very large wheel deltas.
    const float delta = std::clamp(-0.14f * scroll, -4.0f, 4.0f);
    distance_ = std::clamp(distance_ * std::exp(delta), minDistance_, maxDistance_);
}

void OrbitCamera::reset() {
    yaw_ = 20.0f;
    pitch_ = 19.0f;
    distance_ = homeDistance_;
}

void OrbitCamera::frameBounds(glm::vec3 low, glm::vec3 high, float aspect) {
    const glm::dvec3 size = glm::dvec3(high) - glm::dvec3(low);
    const double radius = glm::length(size) * 0.5;
    if (!(radius > 0 && std::isfinite(radius) && aspect > 0 && std::isfinite(aspect)))
        throw std::runtime_error("Cannot frame empty or non-finite asset bounds");
    const double halfAngle = std::atan(std::tan(glm::radians(24.0)) * std::min(1.0f, aspect));
    target_ = glm::vec3(glm::dvec3(low) + 0.5 * size);
    homeDistance_ = static_cast<float>(1.07 * radius / std::sin(halfAngle));
    maxDistance_ = homeDistance_ * 8;
    minDistance_ = static_cast<float>(radius * 0.1);
    near_ = static_cast<float>(radius * 0.01);
    far_ = maxDistance_ + static_cast<float>(2 * radius);
    if (!(near_ > 0 && std::isfinite(far_))) throw std::runtime_error("Asset exceeds camera range");
    reset();
}

} // namespace renderlab
