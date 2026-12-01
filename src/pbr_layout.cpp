#include "pbr_layout.hpp"

namespace renderlab {
namespace {
constexpr float receiverZ = -1.6f;
}

glm::vec3 PbrLayout::center(int row, int col) {
    return {(col - 2) * 2.4f, (row - 2) * 2.4f, 0};
}

float PbrLayout::sphereExtent() const {
    return single ? sphereRadius : center(4, 4).x + sphereRadius;
}

float PbrLayout::extent() const {
    return sphereExtent() + (receiver ? 1.3f : 0.f);
}

glm::vec3 PbrLayout::boundsLow() const {
    return {-extent(), -extent(), receiver ? receiverZ : -sphereRadius};
}

glm::vec3 PbrLayout::boundsHigh() const {
    return {extent(), extent(), sphereRadius};
}

glm::mat4 PbrLayout::receiverModel() const {
    // Map the local XZ plane and its +Y normal to a world XY board facing +Z.
    const float s = extent();
    return {{s, 0, 0, 0}, {0, 0, s, 0}, {0, -s, 0, 0}, {0, 0, receiverZ, 1}};
}

void PbrLayout::frameCamera(OrbitCamera& camera, float aspect) const {
    const glm::vec3 size{sphereExtent(), sphereExtent(), sphereRadius};
    camera.frameBounds(-size, size, aspect);
    if (receiver) camera.includeClipBounds(boundsLow(), boundsHigh());
    camera.setHomeAngles(0, 0);
}

} // namespace renderlab
