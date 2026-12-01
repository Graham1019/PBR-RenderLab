#include "shadow_fit.hpp"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/vector_relational.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace renderlab {
namespace {
bool finite(glm::vec3 p) {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
}
} // namespace

glm::mat4 fitShadow(glm::vec3 low, glm::vec3 high, glm::vec3 propagation) {
    if (!finite(low) || !finite(high) || !finite(propagation) ||
        glm::any(glm::greaterThan(low,high)) || glm::any(glm::lessThan(low,glm::vec3(-10000))) ||
        glm::any(glm::greaterThan(high,glm::vec3(10000))))
        throw std::invalid_argument("Invalid directional shadow bounds or direction");

    const glm::dvec3 center = (glm::dvec3(low) + glm::dvec3(high)) * .5;
    const glm::dvec3 extent = (glm::dvec3(high) - glm::dvec3(low)) * .5;
    const double size = std::max({extent.x,extent.y,extent.z});
    const glm::dvec3 centerAbs = glm::abs(center);
    const double magnitude = std::max({centerAbs.x,centerAbs.y,centerAbs.z});
    // Thin/degenerate bounds and translated tiny objects still need a representable depth interval.
    const double pad = std::max({1.e-4, .10 * size, 64.0 * std::numeric_limits<float>::epsilon()*magnitude});
    const glm::dvec3 input(propagation);
    const auto magnitudeInput = glm::abs(input);
    const auto direction = std::max({magnitudeInput.x,magnitudeInput.y,magnitudeInput.z}) > 1.e-8
        ? glm::normalize(input) : glm::dvec3(0,0,-1);
    const glm::dvec3 up = std::abs(direction.y) > .98 ? glm::dvec3(0,0,1) : glm::dvec3(0,1,0);
    const auto side = glm::normalize(glm::cross(direction,up));
    const std::array axes{side, glm::cross(side,direction), direction};
    glm::dmat4 clip(1);
    for (int row=0; row<3; ++row) {
        // For a centered AABB the extremal projection equals dot(abs(axis), halfExtents).
        const auto axis = axes[row] / (glm::dot(glm::abs(axes[row]),extent) + pad);
        for (int k=0; k<3; ++k) clip[k][row] = axis[k];
        clip[3][row] = -glm::dot(axis,center);
    }
    return glm::mat4(clip);
}

} // namespace renderlab
