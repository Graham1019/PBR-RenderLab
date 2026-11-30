#include "demo_scene.hpp"

#include "geometry.hpp"

#include <glm/geometric.hpp>

namespace renderlab {

DemoScene::DemoScene(const std::filesystem::path& shaders)
    : program(shaders), ground(makePlane(10.0f)), cube(makeCube(1.5f)), sphere(makeSphere()) {
    cubePose.translation = {-1.45f, 0.75f, 0.65f};
    cubePose.rotationDegrees.y = -18.0f;
    spherePose.translation = {-0.1f, 1.0f, -1.0f};
    ellipsoidPose.translation = {1.8f, 0.0f, 0.65f};
    ellipsoidPose.rotationDegrees = {0.0f, 25.0f, -34.0f};
    ellipsoidPose.scale = {0.65f, 1.40f, 0.50f};
    // Height of this transformed unit sphere above its centre along world +Y.
    const auto m = ellipsoidPose.model();
    ellipsoidPose.translation.y = glm::length(glm::vec3(m[0][1], m[1][1], m[2][1]));
}

void DemoScene::draw(int width, int height) const {
    const auto view = camera.view();
    const auto projection = camera.projection(width, height);
    auto drawObject = [&](const Mesh& mesh, const Transform& pose, glm::vec3 color) {
        program.draw(mesh, pose.model(), pose.normalMatrix(), view, projection, color, mode);
    };
    drawObject(ground, {}, {0.20f, 0.25f, 0.32f});
    drawObject(cube, cubePose, {0.92f, 0.42f, 0.22f});
    drawObject(sphere, spherePose, {0.26f, 0.69f, 0.87f});
    drawObject(sphere, ellipsoidPose, {0.96f, 0.74f, 0.27f});
}

} // namespace renderlab
