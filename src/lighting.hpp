#pragma once

#include <glm/vec3.hpp>

#include <array>
#include <cstddef>

namespace renderlab {

struct DirectionalLight {
    bool enabled = false;
    glm::vec3 direction{0, 0, -1}; // World-space direction of propagation.
    glm::vec3 color{1};
    float intensity = 0;
};

struct PointLight {
    bool enabled = false;
    glm::vec3 position{};
    glm::vec3 color{1};
    float intensity = 0;
    float minDistance = 1;
};

struct Lighting {
    static constexpr std::size_t pointCount = 4;
    DirectionalLight directional;
    std::array<PointLight, pointCount> points{};

    void validate() const;
    bool needsFloat32() const;
};

Lighting defaultLighting(glm::vec3 center, float radius);
bool lightingControls(Lighting& lights, glm::vec3 center, float radius);

} // namespace renderlab
