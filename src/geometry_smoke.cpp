#include "geometry_smoke.hpp"
#include "geometry.hpp"
#include "gpu.hpp"
#include "scene_math.hpp"

#include <glad/gl.h>
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/geometric.hpp>

#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

namespace renderlab {
namespace {

struct Sample {
    int x, y;
};

Sample at(int width, int height, float x, float y) {
    return {static_cast<int>(static_cast<float>(width) * x),
            static_cast<int>(static_cast<float>(height) * y)};
}

using Color = std::array<GLubyte, 4>;
using Rgb = std::array<int, 3>;

Color readColor(Sample point) {
    Color color{};
    glReadPixels(point.x, point.y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, color.data());
    return color;
}

float readDepth(Sample point) {
    float depth{};
    glReadPixels(point.x, point.y, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &depth);
    return depth;
}

Rgb codes(glm::vec3 color) {
    auto encode = [](float value) { return static_cast<int>(std::lround(value * 255.0f)); };
    return {encode(color.r), encode(color.g), encode(color.b)};
}

bool matchesColor(const char* name, Sample point, const Color& actual, Rgb expected) {
    constexpr int tolerance = 3;
    const bool match = std::abs(actual[0] - expected[0]) <= tolerance &&
                       std::abs(actual[1] - expected[1]) <= tolerance &&
                       std::abs(actual[2] - expected[2]) <= tolerance;
    std::cout << name << " pixel=(" << point.x << ',' << point.y
              << ") rgb=(" << +actual[0] << ',' << +actual[1] << ',' << +actual[2]
              << ") expected=(" << expected[0] << ',' << expected[1] << ',' << expected[2]
              << ") +/- " << tolerance << (match ? " PASS\n" : " FAIL\n");
    return match;
}

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(std::string("Geometry smoke: ") + message);
}

float checkDepth(const char* name, Sample point, float expected) {
    constexpr float tolerance = 0.0002f;
    const float actual = readDepth(point);
    const bool match = std::abs(actual - expected) <= tolerance;
    std::cout << name << " pixel=(" << point.x << ',' << point.y
              << ") depth=" << actual << " expected=" << expected << " +/- " << tolerance
              << (match ? " PASS\n" : " FAIL\n");
    require(match, "hardware depth sample differs");
    return actual;
}

// A CCW square with constant eye-space Z at every vertex.
MeshData square() {
    const glm::vec3 normal(0, 0, 1);
    return {{{{-1, -1, 0}, normal, {0, 0}}, {{1, -1, 0}, normal, {1, 0}},
             {{ 1,  1, 0}, normal, {1, 1}}, {{-1, 1, 0}, normal, {0, 1}}},
            {0, 1, 2, 0, 2, 3}};
}

void verifyDepth(const GeometryProgram& program, int width, int height,
                 const glm::mat4& projection) {
    const Mesh quad(square());
    const float aspect = static_cast<float>(width) / static_cast<float>(height);
    const glm::mat4 view = glm::translate(glm::mat4(1), glm::vec3(0, 0, -2));
    const glm::vec3 nearColor(0.85f, 0.20f, 0.10f);
    const glm::vec3 farColor(0.10f, 0.35f, 0.85f);

    // With vertical FOV 90 degrees, half the visible height equals the eye depth.
    auto modelAt = [aspect](float eyeDepth, float ndcHalfSize) {
        const glm::mat4 translation = glm::translate(glm::mat4(1), glm::vec3(0, 0, 2 - eyeDepth));
        const float halfHeight = ndcHalfSize * eyeDepth;
        return glm::scale(translation, glm::vec3(halfHeight * aspect, halfHeight, 1));
    };
    const glm::mat4 nearModel = modelAt(3, 0.35f);
    const glm::mat4 farModel = modelAt(7, 0.80f);
    const Sample overlap = at(width, height, 0.57f, 0.54f);
    const Sample farOnly = at(width, height, 0.77f, 0.53f);
    auto render = [&](DebugView mode, bool nearFirst) {
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        auto draw = [&](const glm::mat4& model, glm::vec3 color) {
            program.draw(quad, model, glm::transpose(glm::inverse(glm::mat3(model))),
                         view, projection, color, mode);
        };
        if (nearFirst) draw(nearModel, nearColor);
        draw(farModel, farColor);
        if (!nearFirst) draw(nearModel, nearColor);
    };

    // Conventional perspective window depth is f/(f-n) - fn/((f-n)*d).
    // n=1, f=10 and d=3,7 reduce to these exact fractions.
    for (bool nearFirst : {false, true}) {
        std::cout << "unlit order=" << (nearFirst ? "near,far" : "far,near") << '\n';
        render(DebugView::Unlit, nearFirst);
        require(matchesColor("overlap", overlap, readColor(overlap), codes(nearColor)),
                "near surface did not win overlap");
        require(matchesColor("far only", farOnly, readColor(farOnly), codes(farColor)),
                "far surface missing");
        const float nearDepth = checkDepth("near attachment", overlap, 20.f / 27.f);
        const float farDepth = checkDepth("far attachment", farOnly, 20.f / 21.f);
        require(nearDepth < farDepth, "near depth must be smaller than far depth");
    }

    render(DebugView::LinearDepth, true);
    // Eye distances 3 and 7 map to 2/14 and 6/14 across the [1,15] m preview.
    const auto nearGray = readColor(overlap);
    const auto farGray = readColor(farOnly);
    require(matchesColor("linear near", overlap, nearGray, {36, 36, 36}), "near linear grayscale differs");
    require(matchesColor("linear far", farOnly, farGray, {109, 109, 109}), "far linear grayscale differs");
    require(nearGray[0] < farGray[0], "linear preview order differs");

    glDisable(GL_DEPTH_TEST);
    render(DebugView::Unlit, true);
    glEnable(GL_DEPTH_TEST);
    const auto noDepth = readColor(overlap);
    require(!matchesColor("negative depth-off (expect FAIL)", overlap, noDepth, codes(nearColor)),
            "occlusion assertion accepted disabled depth test");
    require(matchesColor("negative depth-off last submitted", overlap, noDepth, codes(farColor)),
            "disabled-depth control did not produce the far color");
}

void verifyNormal(const GeometryProgram& program, int width, int height,
                  const glm::mat4& projection) {
    // The local origin lies at the centroid and stays on the screen center ray.
    const glm::vec3 a(-0.9f, -0.6f, -0.6f), b(1.1f, -0.4f, 0.8f), c = -(a + b);
    const glm::vec3 normal = glm::normalize(glm::cross(b - a, c - a));
    const Mesh triangle(MeshData{{{a, normal, {0, 0}}, {b, normal, {1, 0}}, {c, normal, {0, 1}}},
                                 {0, 1, 2}});
    Transform transform;
    transform.translation = {0, 0, -3};
    transform.rotationDegrees = {8, 15, 27};
    transform.scale = {1.8f, 0.55f, 1.1f};
    const glm::mat4 model = transform.model();
    // Roll the camera so returning a view-space normal would change the expected RGB.
    const glm::mat4 rolled = glm::rotate(glm::mat4(1), glm::radians(39.f), glm::vec3(0, 0, 1));
    const glm::mat4 view = glm::translate(rolled, glm::vec3(0, 0, -2));
    auto world = [&](glm::vec3 p) { return glm::vec3(model * glm::vec4(p, 1)); };
    const glm::vec3 expectedNormal = glm::normalize(glm::cross(world(b) - world(a), world(c) - world(a)));
    const Rgb expected = codes(expectedNormal * 0.5f + 0.5f);
    const Sample center = at(width, height, 0.50f, 0.50f);
    auto sample = [&](const glm::mat3& normalMatrix) {
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        program.draw(triangle, model, normalMatrix, view, projection, glm::vec3(1), DebugView::WorldNormal);
        return readColor(center);
    };
    require(matchesColor("world normal", center, sample(transform.normalMatrix()), expected),
            "world normal differs from the world-space edge cross product");

    const auto wrong = sample(glm::mat3(model));
    require(!matchesColor("negative model normal (expect FAIL)", center, wrong, expected),
            "normal assertion accepted the direct model transform");
    const glm::vec3 wrongDirection = glm::normalize(glm::mat3(model) * normal);
    require(matchesColor("negative direct-model result", center, wrong, codes(wrongDirection * 0.5f + 0.5f)),
            "negative normal control did not produce the direct-model direction");
}

void verifyInterpolatedNormal(const GeometryProgram& program, int width, int height) {
    // Identity MVP puts this triangle directly in NDC with equal clip W at all corners.
    // The two lower vertex normals tilt 60 degrees in opposite directions.
    constexpr float extent = 0.8f;
    const float tilt = std::sqrt(0.75f);
    const Mesh triangle(MeshData{{{{-extent, -extent, 0}, {-tilt, 0, 0.5f}, {0, 0}},
                                  {{ extent, -extent, 0}, { tilt, 0, 0.5f}, {1, 0}},
                                  {{ 0,       extent, 0}, {    0, 0, 1.0f}, {0, 1}}},
                                 {0, 1, 2}});
    const Sample center = at(width, height, 0.5f, 0.5f);
    const float x = (2.0f * static_cast<float>(center.x) + 1.0f) / static_cast<float>(width) - 1.0f;
    const float y = (2.0f * static_cast<float>(center.y) + 1.0f) / static_cast<float>(height) - 1.0f;
    const float topWeight = (y + extent) / (2.0f * extent);
    const glm::vec3 interpolated{tilt * x / extent, 0, 0.5f + 0.5f * topWeight};
    const Rgb expected = codes(glm::normalize(interpolated) * 0.5f + 0.5f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    const glm::mat4 identity(1);
    program.draw(triangle, identity, glm::mat3(1), identity, identity, glm::vec3(1), DebugView::WorldNormal);
    require(matchesColor("interpolated world normal", center, readColor(center), expected),
            "interpolated world normal must be normalized at the fragment");
}

} // namespace

void verifyGeometryPixels(const GeometryProgram& program, int width, int height) {
    require(width >= 64 && height >= 64, "fixture requires at least 64 x 64 drawable pixels");
    GLint drawFramebuffer{}, readFramebuffer{};
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &drawFramebuffer);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &readFramebuffer);
    require(drawFramebuffer == 0 && readFramebuffer == 0, "expected the window framebuffer");
    require(!glIsEnabled(GL_FRAMEBUFFER_SRGB), "diagnostic RGB requires framebuffer sRGB off");
    glReadBuffer(GL_BACK);
    std::cout << "fixture framebuffer=default read=GL_BACK sRGB=off\n";
    const float aspect = static_cast<float>(width) / static_cast<float>(height);
    const auto projection = glm::perspectiveRH_NO(glm::radians(90.f), aspect, 1.f, 10.f);
    verifyDepth(program, width, height, projection);
    verifyNormal(program, width, height, projection);
    verifyInterpolatedNormal(program, width, height);
}

} // namespace renderlab
