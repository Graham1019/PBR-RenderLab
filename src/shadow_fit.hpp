#pragma once

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

namespace renderlab {
// Right-handed world, light direction follows the rays. Maps a padded world
// AABB to OpenGL NDC, with depth increasing along the propagation direction.
glm::mat4 fitShadow(glm::vec3 low, glm::vec3 high, glm::vec3 propagation);
} // namespace renderlab
