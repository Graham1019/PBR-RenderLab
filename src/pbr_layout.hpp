#pragma once

#include "scene_math.hpp"

namespace renderlab {

struct PbrLayout {
    bool single;
    bool receiver;
    static constexpr float sphereRadius = 1.f;
    static glm::vec3 center(int row, int col);
    float sphereExtent() const;
    glm::vec3 boundsLow() const;
    glm::vec3 boundsHigh() const;
    glm::mat4 receiverModel() const;
    void frameCamera(OrbitCamera& camera, float aspect) const;

private:
    float extent() const;
};

} // namespace renderlab
