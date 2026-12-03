#pragma once

#include <glm/mat3x3.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

namespace renderlab {

inline constexpr float maxSceneCoordinate = 10000.0f;

// Returns the framing radius in metres, rejecting bounds outside the float camera domain.
double framingRadius(glm::vec3 low, glm::vec3 high);

struct Transform {
    glm::vec3 translation{0.0f};
    glm::vec3 rotationDegrees{0.0f};
    glm::vec3 scale{1.0f};

    // Column vectors: T * Rz * Ry * Rx * S. Only positive, well-scaled axes.
    glm::mat4 model() const;
    glm::mat3 normalMatrix() const;
};

class OrbitCamera {
public:
    glm::vec3 position() const;
    glm::vec3 target() const { return target_; }
    float yawDegrees() const { return yaw_; }
    float pitchDegrees() const { return pitch_; }
    float distance() const { return distance_; }
    float fovDegrees() const { return fov_; }
    float nearPlane() const;
    float farPlane() const;

    glm::mat4 view() const;
    glm::mat4 projection(int width, int height) const;
    void orbit(float yawDeltaDegrees, float pitchDeltaDegrees);
    void zoom(float scroll);
    void setFov(float degrees);
    void reframeAspect(float oldAspect, float newAspect);
    void reset();
    void frameBounds(glm::vec3 low, glm::vec3 high, float aspect);
    // Include additional geometry in the depth range about the current orbit target.
    void includeClipBounds(glm::vec3 low, glm::vec3 high);
    void setHomeAngles(float yawDegrees, float pitchDegrees);

private:
    static constexpr float homeFovDegrees = 48.f;
    glm::vec3 target_{0.0f, 0.8f, 0.0f};
    float homeDistance_ = 8.0f, minDistance_ = 1.5f, maxDistance_ = 30.0f;
    float clipRadius_{};
    float fov_ = homeFovDegrees;
    float homeYaw_ = 20.0f, homePitch_ = 19.0f;
    float yaw_ = 20.0f;
    float pitch_ = 19.0f;
    float distance_ = 8.0f;
};

} // namespace renderlab
