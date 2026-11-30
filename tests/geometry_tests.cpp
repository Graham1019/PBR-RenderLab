#include "geometry.hpp"
#include "scene_math.hpp"

#include <glm/geometric.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {

using namespace renderlab;

void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

bool close(float a, float b, float tolerance = 1.0e-5f) {
    return std::abs(a - b) <= tolerance;
}

bool close(glm::vec3 a, glm::vec3 b) {
    return glm::length(a - b) <= 1.0e-4f;
}

template<typename Action>
void expectInvalid(Action action, const char* message) {
    try {
        action();
    } catch (const std::invalid_argument&) {
        return;
    }
    throw std::runtime_error(message);
}

void checkTopology(const MeshData& mesh, std::size_t triangles) {
    check(mesh.indices.size() == 3 * triangles, "Triangle count");
    std::vector<bool> used(mesh.vertices.size(), false);
    for (auto i : mesh.indices) {
        check(i < mesh.vertices.size(), "Index range");
        used[i] = true;
    }
    check(std::all_of(used.begin(), used.end(), [](bool b) { return b; }), "Unused vertex");
    for (const Vertex& vertex : mesh.vertices) {
        check(vertex.uv.x >= 0 && vertex.uv.x <= 1 && vertex.uv.y >= 0 && vertex.uv.y <= 1,
              "UV domain");
        check(close(glm::length(vertex.normal), 1.0f), "Non-unit normal");
    }
    for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
        const auto& a = mesh.vertices[mesh.indices[i]];
        const auto& b = mesh.vertices[mesh.indices[i + 1]];
        const auto& c = mesh.vertices[mesh.indices[i + 2]];
        auto face = glm::cross(b.position - a.position, c.position - a.position);
        check(glm::length(face) > 1.0e-7f, "Degenerate triangle");
        check(glm::dot(face, a.normal) > 0 && glm::dot(face, b.normal) > 0 &&
              glm::dot(face, c.normal) > 0, "CCW winding disagrees with a vertex normal");
    }
}

void testPrimitives() {
    const auto cube = makeCube(4);
    checkTopology(cube, 12);
    check(cube.vertices.size() == 24, "Cube must split edges into six separate faces");
    std::array<int, 6> faces{};
    for (const auto& v : cube.vertices) {
        int normalAxes = 0;
        for (int axis = 0; axis < 3; ++axis) {
            check(close(std::abs(v.position[axis]), 2), "Cube side length");
            if (v.normal[axis] != 0) {
                ++normalAxes;
                check(close(v.normal[axis] * v.position[axis], 2), "Flat outward cube normal");
                ++faces[axis * 2 + (v.normal[axis] > 0 ? 1 : 0)];
            }
        }
        check(normalAxes == 1, "Cube hard edge");
    }
    for (auto count : faces) check(count == 4, "Missing cube face");
    for (std::size_t i = 0; i < cube.indices.size(); i += 3) {
        const auto n = cube.vertices[cube.indices[i]].normal;
        check(n == cube.vertices[cube.indices[i + 1]].normal && n == cube.vertices[cube.indices[i + 2]].normal,
              "Cube triangle crosses a hard edge");
    }

    const auto plane = makePlane(6);
    checkTopology(plane, 2);
    check(plane.vertices.size() == 4, "Plane vertex count");
    for (const auto& v : plane.vertices) {
        check(close(v.position.y, 0) && close(std::abs(v.position.x), 3) &&
              close(std::abs(v.position.z), 3), "Plane dimensions and elevation");
        check(close(v.normal, {0, 1, 0}), "Plane normal");
    }

    constexpr int sectors = 12, stacks = 8;
    auto sphere = makeSphere(3, sectors, stacks);
    checkTopology(sphere, 2 * sectors * (stacks - 1));
    check(sphere.vertices.size() == (sectors + 1) * (stacks - 1) + 2 * sectors,
          "Sphere ring and cap vertex count");
    for (const auto& v : sphere.vertices) {
        check(close(glm::length(v.position), 3), "Sphere radius");
        check(close(v.normal, v.position / 3.0f), "Sphere radial normal");
    }
    for (int row = 0; row < stacks - 1; ++row) {
        const auto& start = sphere.vertices[row * (sectors + 1)];
        const auto& end = sphere.vertices[row * (sectors + 1) + sectors];
        check(start.position == end.position && start.normal == end.normal &&
              close(start.uv.x, 0) && close(end.uv.x, 1), "UV seam endpoints");
    }
    for (std::size_t i = 0; i < sphere.indices.size(); i += 3) {
        std::array<float, 3> u{};
        for (int j = 0; j < 3; ++j) u[j] = sphere.vertices[sphere.indices[i + j]].uv.x;
        const auto [low, high] = std::minmax_element(u.begin(), u.end());
        check(*high - *low <= 1.0f / sectors + 1.0e-5f, "Triangle crosses a longitude seam");
    }
    checkTopology(makeSphere(1, 3, 2), 6); // only caps, the two poles share the equatorial ring

    expectInvalid([] { makeCube(0); }, "Zero cube size accepted");
    expectInvalid([] { makePlane(-1); }, "Negative plane size accepted");
    expectInvalid([] { makeSphere(std::numeric_limits<float>::quiet_NaN()); }, "NaN radius accepted");
    expectInvalid([] { makeSphere(1, 2, 3); }, "Two longitude sectors accepted");
    expectInvalid([] { makeSphere(1, 4, 1); }, "Missing latitude ring accepted");
    expectInvalid([] { makeSphere(1, 513, 4); }, "Excessive sector count accepted");
    expectInvalid([] { makeSphere(1, 4, 257); }, "Excessive stack count accepted");
}

void testTransform() {
    Transform t{{10, -2, 1}, {90, 90, 90}, {2, 3, 4}};
    // (1,2,3) -> (2,6,12) -> (2,-12,6) -> (6,-12,-2) -> (12,6,-2) -> (22,4,-1).
    check(close(glm::vec3(t.model() * glm::vec4(1, 2, 3, 1)), {22, 4, -1}), "TRS order");
    check(close(glm::vec3(t.model() * glm::vec4(0, 0, 0, 1)), t.translation), "Translation");
    t.rotationDegrees = {13, -42, 31};
    t.scale = {2.2f, 0.5f, 1.4f};
    const glm::vec3 p{3, 1, 2}, q{4, 2, 2}, r{3, 2, 3};
    auto world = [&](glm::vec3 v) { return glm::vec3(t.model() * glm::vec4(v, 1)); };
    auto edgeA = world(q) - world(p);
    auto edgeB = world(r) - world(p);
    const auto geometricNormal = glm::normalize(glm::cross(edgeA, edgeB));
    // Local tangents (1,1,0), (0,1,1) have cross product (1,-1,1).
    const glm::vec3 localNormal{1,-1,1};
    const auto transformed = glm::normalize(t.normalMatrix() * localNormal);
    check(close(geometricNormal, transformed), "Normal disagrees with transformed triangle winding");
    check(close(glm::dot(transformed, edgeA), 0) && close(glm::dot(transformed, edgeB), 0),
          "World normal not perpendicular to tangents");
    const auto wrong = glm::normalize(glm::mat3(t.model()) * localNormal);
    check(glm::dot(wrong, geometricNormal) < 0.85f, "Normal fixture cannot detect direct Model transform");

    t.scale.y = 0;
    expectInvalid([&] { t.normalMatrix(); }, "Singular normal matrix accepted");
    t.scale.y = -1;
    expectInvalid([&] { t.model(); }, "Mirrored transform accepted");
    t.scale.y = 1;
    t.rotationDegrees.x = std::numeric_limits<float>::quiet_NaN();
    expectInvalid([&] { t.normalMatrix(); }, "NaN angle accepted");
    t.rotationDegrees.x = 0;
    t.translation.y = std::numeric_limits<float>::infinity();
    expectInvalid([&] { t.model(); }, "Infinite translation accepted");
}

glm::vec3 ndc(const glm::mat4& projection, glm::vec3 eyePoint) {
    auto clip = projection * glm::vec4(eyePoint, 1);
    return glm::vec3(clip) / clip.w;
}

void testCamera() {
    OrbitCamera camera;
    const auto initialEye = camera.position();
    camera.orbit(-20, -19);
    check(close(camera.position(), {0, 0.8f, 8}), "Yaw/pitch zero eye position");
    auto eyeSpace = [&](glm::vec3 v) { return glm::vec3(camera.view() * glm::vec4(v, 1)); };
    check(close(eyeSpace(camera.position()), {0, 0, 0}), "View origin");
    check(close(eyeSpace(camera.target()), {0, 0, -8}), "View target on -Z");
    check(close(eyeSpace({1, 2.8f, 0}), {1, 2, -8}), "RH view orientation");
    camera.orbit(90, 0);
    check(close(camera.position(), {8, 0.8f, 0}), "Yaw direction");
    camera.orbit(-90, 30);
    check(close(camera.position(), {0, 4.8f, 6.928203f}), "Pitch direction");
    camera.orbit(0, 1000);
    check(close(camera.pitchDegrees(), 85), "Upper pitch clamp");
    camera.orbit(0,-1000);
    check(close(camera.pitchDegrees(), -85), "Lower pitch clamp");
    camera.zoom(1);
    check(camera.distance() < 8 && camera.distance() > 1.5f, "Zoom direction");
    camera.zoom(1000);
    check(close(camera.distance(), 1.5f), "Nearest camera limit");
    camera.zoom(-1000);
    check(close(camera.distance(), 30), "Farthest camera limit");
    camera.reset();
    check(close(camera.position(), initialEye) && close(camera.distance(), 8), "Reset camera");

    const auto p = camera.projection(800, 800);
    check(close(ndc(p, {0, 0, -camera.nearPlane()}).z, -1), "OpenGL near NDC");
    check(close(ndc(p, {0, 0, -camera.farPlane()}).z, 1), "OpenGL far NDC");
    // At unit distance, the half-height of the 48 degree frustum is tan(24 degrees).
    check(close(ndc(p, {0.4452287f, 0.4452287f, -1}), {1, 1, 0.8018018f}),
          "Vertical FOV and interior perspective depth");
    const auto wide = camera.projection(1600, 800);
    check(close(ndc(wide, {0.4452287f, 0.4452287f, -1}), {0.5f, 1, 0.8018018f}),
          "Projection aspect follows framebuffer size");

    expectInvalid([&] { camera.projection(0, 7); }, "Zero width accepted");
    expectInvalid([&] { camera.projection(7,-1); }, "Negative height accepted");
    expectInvalid([&] { camera.orbit(1, std::numeric_limits<float>::quiet_NaN()); }, "NaN orbit accepted");
    expectInvalid([&] { camera.zoom(std::numeric_limits<float>::infinity()); }, "Infinite scroll accepted");
    check(close(camera.position(), initialEye), "Invalid input changed camera state");

    camera.frameBounds({700, 80, -50}, {900, 120, 50}, 0.45f);
    check(close(camera.target(), {800, 100, 0}), "Frame a translated asset");
    const auto fittedEye = camera.position();
    for (float x : {700.f, 900.f}) for (float y : {80.f, 120.f}) for (float z : {-50.f, 50.f}) {
        const auto q = ndc(camera.projection(450, 1000) * camera.view(), {x, y, z});
        check(std::abs(q.x) < 1 && std::abs(q.y) < 1 && std::abs(q.z) < 1, "Asset bounds outside portrait view");
    }
    camera.zoom(3);
    camera.orbit(15, 30);
    camera.reset();
    check(close(camera.position(), fittedEye), "Asset reset must restore model framing");

    // A one-metre panel remains representable near the edge of this lab's world.
    camera.frameBounds({9998,-1,-1}, {10000,1,1}, 1);
    camera.setHomeAngles(0, 0);
    const auto home = camera.position();
    for (float wheel : {1000.f, -1000.f}) {
        camera.zoom(wheel);
        camera.orbit(32, 85);
        const float offset = glm::length(camera.position() - camera.target());
        check(std::abs(offset / camera.distance() - 1) < .005f, "Translated near-vertical orbit lost precision");
        const auto proj = camera.projection(100, 100);
        check(close(ndc(proj, {0,0,-camera.nearPlane()}).z, -1, .0001f) &&
              close(ndc(proj, {0,0,-camera.farPlane()}).z, 1, .0001f), "Framed clip planes indistinguishable");
    }
    camera.reset();
    check(camera.position() == home && camera.yawDegrees() == 0 && camera.pitchDegrees() == 0, "Custom home view");
    expectInvalid([&] { camera.frameBounds({0,0,0}, {1,-1,0}, 1); }, "Inverted bounds accepted");
    expectInvalid([&] { camera.frameBounds({9999,0,0}, {9999.01f,.01f,0}, 1); }, "Unresolvable orbit accepted");
    expectInvalid([&] { camera.frameBounds({0,0,0}, {1,1,1}, 1e-35f); }, "Unresolvable projection accepted");
    expectInvalid([&] { camera.frameBounds({0,0,0}, {1e30f,1,1}, 1); }, "Out-of-range bounds accepted");
    check(camera.position() == home, "Rejected asset framing changed active camera");

    // Exercise very small and large centered bounds at an extreme drawable aspect.
    for (float halfExtent : {.00011f, 10000.f}) {
        camera.frameBounds(glm::vec3(-halfExtent), glm::vec3(halfExtent), 1.0f / 16384);
        for (float scroll : {0.f, -1000.f}) {
            camera.zoom(scroll);
            const auto vp = camera.projection(1, 16384) * camera.view();
            for (float x : {-halfExtent, halfExtent}) for (float z : {-halfExtent, halfExtent}) {
                const auto clip = ndc(vp, {x,halfExtent,z});
                check(std::abs(clip.x)<1 && std::abs(clip.y)<1 && std::abs(clip.z)<1,
                      "Boundary-scale asset outside narrow framebuffer");
            }
            camera.reset();
        }
    }
}

} // namespace

int main() {
    try {
        testPrimitives();
        testTransform();
        testCamera();
        std::cout << "Geometry topology, transforms, normal matrix and orbit camera passed\n";
    } catch (const std::exception& e) {
        std::cerr << "Geometry/math test failure: " << e.what() << '\n';
        return 1;
    }
}
