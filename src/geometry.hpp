#pragma once

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <cstdint>
#include <vector>

namespace renderlab {

struct Vertex {
    glm::vec3 position;
    glm::vec3 normal;
    glm::vec2 uv;
    glm::vec4 tangent{1.0f, 0.0f, 0.0f, 1.0f};
};

struct MeshData {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
};

// Lengths are in metres. Cube and sphere are centred at the origin.
MeshData makeCube(float side = 1.0f);
MeshData makeSphere(float radius = 1.0f, int sectors = 48, int stacks = 24);
MeshData makePlane(float side = 1.0f);

} // namespace renderlab
