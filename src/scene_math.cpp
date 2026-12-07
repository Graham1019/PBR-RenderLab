#include "scene_math.hpp"

#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/matrix.hpp>
#include <glm/trigonometric.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace renderlab {
namespace {
void validateBounds(glm::vec3 low, glm::vec3 high) {
    for (int axis = 0; axis < 3; ++axis) {
        if (!(low[axis] >= -maxSceneCoordinate && low[axis] <= high[axis] && high[axis] <= maxSceneCoordinate))
            throw std::invalid_argument("Unordered or out-of-range world bounds (+/-10000 m)");
    }
}
} // namespace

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

float OrbitCamera::nearPlane() const {
    return clipRadius_ > 0 ? std::max(0.01f * clipRadius_, distance_ - 1.25f * clipRadius_) : 0.1f;
}

float OrbitCamera::farPlane() const {
    return clipRadius_ > 0 ? distance_ + 1.25f * clipRadius_ : 100.0f;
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

void OrbitCamera::reframeAspect(float oldAspect, float newAspect) {
    if (!(oldAspect > 0 && newAspect > 0) || !std::isfinite(oldAspect) || !std::isfinite(newAspect))
        throw std::invalid_argument("Framing requires finite positive aspect ratios");
    const auto fit = [](float aspect) {
        return std::sin(std::atan(std::tan(glm::radians(0.5f * homeFovDegrees)) * std::min(1.f, aspect)));
    };
    const float scale = fit(oldAspect) / fit(newAspect);
    homeDistance_ *= scale;
    maxDistance_ *= scale;
    distance_ = std::clamp(distance_ * scale, minDistance_, maxDistance_);
}

void OrbitCamera::setFov(float degrees) {
    if (!(degrees >= 28.f && degrees <= 75.f)) throw std::invalid_argument("FOV requires [28,75] degrees");
    fov_ = degrees;
}

void OrbitCamera::reset() {
    fov_ = homeFovDegrees;
    yaw_ = homeYaw_;
    pitch_ = homePitch_;
    distance_ = homeDistance_;
}

void OrbitCamera::setHomeAngles(float yawDegrees, float pitchDegrees) {
    if (!std::isfinite(yawDegrees) || !std::isfinite(pitchDegrees) || std::abs(pitchDegrees) > 85.0f)
        throw std::invalid_argument("Invalid home orbit angles");
    homeYaw_ = std::remainder(yawDegrees, 360.0f);
    homePitch_ = pitchDegrees;
    reset();
}

double framingRadius(glm::vec3 low, glm::vec3 high) {
    validateBounds(low, high);
    const double radius = 0.5 * glm::length(glm::dvec3(high) - glm::dvec3(low));
    if (radius < 0.0001) throw std::invalid_argument("Scene bounding radius below 0.0001 m");
    // At the closest zoom even a near-vertical orbit needs a distinguishable horizontal offset.
    const glm::vec3 center = glm::abs(glm::vec3(0.5 * (glm::dvec3(low) + glm::dvec3(high))));
    const float largest = std::max({center.x, center.y, center.z});
    const double spacing = std::nextafter(largest, std::numeric_limits<float>::infinity()) - largest;
    if (radius * 0.1 < 64 * spacing)
        throw std::invalid_argument("Scene too small relative to frame center for a float orbit camera");
    return radius;
}

void OrbitCamera::frameBounds(glm::vec3 low, glm::vec3 high, float aspect) {
    const double radius = framingRadius(low, high);
    if (!(aspect > 0 && std::isfinite(aspect))) throw std::invalid_argument("Invalid framing aspect ratio");
    const double halfAngle = std::atan(std::tan(glm::radians(0.5 * homeFovDegrees)) * std::min(1.0, double(aspect)));
    const double home = 1.07 * radius / std::sin(halfAngle);
    if (8 * home > radius * 1e6) throw std::invalid_argument("Aspect ratio exceeds float framing precision");
    target_ = glm::vec3(0.5 * (glm::dvec3(low) + glm::dvec3(high)));
    clipRadius_ = static_cast<float>(radius);
    homeDistance_ = static_cast<float>(home);
    maxDistance_ = static_cast<float>(8 * home);
    minDistance_ = static_cast<float>(radius * 0.1);
    reset();
}

void OrbitCamera::includeClipBounds(glm::vec3 low, glm::vec3 high) {
    validateBounds(low, high);
    // The farthest AABB corner from the orbit target may use coordinates from both endpoints.
    const auto cornerOffset = glm::max(target_ - low, high - target_);
    clipRadius_ = std::max(clipRadius_, glm::length(cornerOffset));
}

} // namespace renderlab
