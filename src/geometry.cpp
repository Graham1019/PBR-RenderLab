#include "geometry.hpp"

#include <cmath>
#include <numbers>
#include <stdexcept>

namespace renderlab {
namespace {

void checkLength(float value) {
    // Keep vertex arithmetic representable even at the smallest permitted cap.
    if (!(value >= 1.0e-4f && value <= 1.0e4f)) {
        throw std::invalid_argument("Primitive size must be in [0.0001, 10000] metres");
    }
}

void addQuad(MeshData& mesh, glm::vec3 centre, glm::vec3 right,
             glm::vec3 up, glm::vec3 normal) {
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.vertices.insert(mesh.vertices.end(), {
        {centre - right - up, normal, {0, 0}},
        {centre + right - up, normal, {1, 0}},
        {centre + right + up, normal, {1, 1}},
        {centre - right + up, normal, {0, 1}}
    });
    mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
}

} // namespace

MeshData makeCube(float side) {
    checkLength(side);
    const float h = side * 0.5f;
    const glm::vec3 x{h, 0, 0}, y{0, h, 0}, z{0, 0, h};
    MeshData mesh;
    mesh.vertices.reserve(24);
    mesh.indices.reserve(36);
    addQuad(mesh,  x, -z, y, { 1, 0, 0});
    addQuad(mesh, -x,  z, y, {-1, 0, 0});
    addQuad(mesh,  y,  x,-z, { 0, 1, 0});
    addQuad(mesh, -y,  x, z, { 0,-1, 0});
    addQuad(mesh,  z,  x, y, { 0, 0, 1});
    addQuad(mesh, -z, -x, y, { 0, 0,-1});
    return mesh;
}

MeshData makePlane(float side) {
    checkLength(side);
    MeshData mesh;
    const float h = side * 0.5f;
    addQuad(mesh, {0, 0, 0}, {h, 0, 0}, {0, 0, -h}, {0, 1, 0});
    return mesh;
}

MeshData makeSphere(float radius, int sectors, int stacks) {
    checkLength(radius);
    if (sectors < 3 || sectors > 512 || stacks < 2 || stacks > 256) {
        throw std::invalid_argument("Sphere requires 3..512 sectors and 2..256 stacks");
    }
    MeshData mesh;
    mesh.vertices.reserve((stacks - 1) * (sectors + 1) + 2 * sectors);
    mesh.indices.reserve(6 * sectors * (stacks - 1));
    for (int row = 1; row < stacks; ++row) {
        const float v = static_cast<float>(row) / static_cast<float>(stacks);
        const float theta = std::numbers::pi_v<float> * v;
        for (int col = 0; col <= sectors; ++col) {
            const float u = static_cast<float>(col) / static_cast<float>(sectors);
            // Duplicate the first longitude exactly at U=1 for seam interpolation.
            const float phi = col == sectors ? 0.0f : 2.0f * std::numbers::pi_v<float> * u;
            const glm::vec3 normal{std::sin(theta) * std::cos(phi), std::cos(theta),
                                   std::sin(theta) * std::sin(phi)};
            mesh.vertices.push_back({radius * normal, normal, {u, 1.0f - v}});
        }
    }
    const auto stride = static_cast<std::uint32_t>(sectors + 1);
    for (int row = 0; row < stacks - 2; ++row) {
        for (int col = 0; col < sectors; ++col) {
            const auto a = static_cast<std::uint32_t>(row * (sectors + 1) + col);
            mesh.indices.insert(mesh.indices.end(),
                                {a, a + 1, a + stride, a + 1, a + stride + 1, a + stride});
        }
    }
    const auto lastRing = static_cast<std::uint32_t>(stacks - 2) * stride;
    for (int col = 0; col < sectors; ++col) {
        const float u = (static_cast<float>(col) + 0.5f) / static_cast<float>(sectors);
        const auto i = static_cast<std::uint32_t>(col);
        const auto north = static_cast<std::uint32_t>(mesh.vertices.size());
        // Each pole vertex belongs to one wedge; its U lies between the two meridians.
        mesh.vertices.push_back({{0, radius, 0}, {0, 1, 0}, {u, 1}});
        mesh.vertices.push_back({{0,-radius, 0}, {0,-1, 0}, {u, 0}});
        mesh.indices.insert(mesh.indices.end(),
                            {north, i + 1, i, lastRing + i, lastRing + i + 1, north + 1});
    }
    return mesh;
}

} // namespace renderlab
