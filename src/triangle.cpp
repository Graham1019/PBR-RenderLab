#include "triangle.hpp"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <array>
#include <cstddef>
#include <type_traits>

namespace renderlab {
namespace {

struct ColorVertex {
    glm::vec2 position;
    glm::vec3 color;
};
static_assert(std::is_standard_layout_v<ColorVertex>);

const std::array<ColorVertex, 3> vertices{{
    {{-0.60f, -0.65f}, {1.00f, 0.10f, 0.12f}},
    {{ 0.84f, -0.65f}, {0.10f, 0.95f, 0.25f}},
    {{ 0.20f,  0.72f}, {0.15f, 0.35f, 1.00f}},
}};

} // namespace

Triangle::Triangle(const std::filesystem::path& shaderDir)
    : program_(shaderDir / "triangle.vert", shaderDir / "triangle.frag") {
    vao_.bind();
    vertices_.upload(GL_ARRAY_BUFFER, sizeof(vertices), vertices.data());
    setFloatAttribute(0, 2, sizeof(ColorVertex), offsetof(ColorVertex, position));
    setFloatAttribute(1, 3, sizeof(ColorVertex), offsetof(ColorVertex, color));
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void Triangle::draw() const {
    program_.use();
    vao_.bind();
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glUseProgram(0);
}

} // namespace renderlab
