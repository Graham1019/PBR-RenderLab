#pragma once

#include "gpu.hpp"
#include "scene_math.hpp"

#include <filesystem>

namespace renderlab {

struct DemoScene {
    explicit DemoScene(const std::filesystem::path& shaders);
    void draw(int width, int height) const;

    GeometryProgram program;
    Mesh ground, cube, sphere;
    OrbitCamera camera;
    DebugView mode = DebugView::Unlit;
    Transform cubePose, spherePose, ellipsoidPose;
};

} // namespace renderlab
