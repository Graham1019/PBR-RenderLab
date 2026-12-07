#include "geometry.hpp"
#include "pbr_layout.hpp"

#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <numbers>
#include <stdexcept>

namespace {
using namespace renderlab;

void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

void checkReceiverPoint(OrbitCamera& camera, glm::vec3 point, int width, int height) {
    const auto eyePoint = camera.view() * glm::vec4(point, 1);
    const auto clip = camera.projection(width, height) * eyePoint;
    const auto ndc = glm::vec3(clip) / clip.w;
    std::cout << std::fixed << std::setprecision(7) << width << 'x' << height
              << " yaw=" << camera.yawDegrees() << " pitch=" << camera.pitchDegrees()
              << " distance=" << camera.distance() << " near=" << camera.nearPlane()
              << " far=" << camera.farPlane() << " depth=" << -eyePoint.z
              << " ndc=(" << ndc.x << ',' << ndc.y << ',' << ndc.z << ")\n";
    const auto eye = camera.position();
    const auto ray = glm::normalize(point - eye);
    require(eye.z > point.z && glm::length(glm::cross(eye, ray)) > 1.f,
            "Fixture must face the eye and the sightline must miss the unit sphere");
    require(clip.w > 0 && std::abs(ndc.x) < 1 && std::abs(ndc.y) < 1,
            "Receiver point must be inside the image");
    require(camera.nearPlane() > 0 && camera.farPlane() > camera.nearPlane(),
            "Projection needs ordered, positive clipping planes");
    require(-eyePoint.z > camera.nearPlane() && -eyePoint.z < camera.farPlane() && std::abs(ndc.z) < 1,
            "Unoccluded receiver point lies outside the camera depth range");
}

void checkSingleSphereSwitch(int width, int height) {
    const float aspect = static_cast<float>(width) / height;
    // Fit the bounding sphere of the unit cube using the narrower image angle.
    const double halfFov = 24.0 * std::numbers::pi / 180.0;
    const double fitAngle = std::atan(std::tan(halfFov) * std::min(1.0, double(width) / height));
    const double expectedDistance = 1.07 * std::sqrt(3.0) / std::sin(fitAngle);
    for (bool receiver : {false, true}) {
        OrbitCamera home;
        PbrLayout{true, receiver}.frameCamera(home, aspect);
        const auto checkHome = [&](const OrbitCamera& camera) {
            require(camera.fovDegrees() == 48 && std::abs(camera.distance() - expectedDistance) < 1.e-5,
                    "Single sphere must fit at the reset FOV");
            require(camera.target() == home.target() && camera.view() == home.view() &&
                    camera.projection(width, height) == home.projection(width, height),
                    "Layout switch and R must restore the same pose and clipping planes");
        };
        for (float entryFov : {48.f, 75.f}) {
            OrbitCamera camera;
            PbrLayout{false, receiver}.frameCamera(camera, aspect);
            camera.setFov(entryFov);
            PbrLayout{true, receiver}.frameCamera(camera, aspect);
            std::cout << width << 'x' << height << " receiver=" << receiver << " entryFov=" << entryFov
                      << " homeFov=" << camera.fovDegrees() << " distance=" << camera.distance()
                      << " expected=" << expectedDistance << '\n';
            checkHome(camera);
            camera.setFov(32);
            camera.orbit(23, -8);
            camera.zoom(2);
            camera.reset();
            checkHome(camera);
        }
    }
}

void checkLayout(bool single, bool receiver, int width, int height) {
    const PbrLayout layout{single, receiver};
    OrbitCamera camera;
    const float aspect = static_cast<float>(width) / height;
    layout.frameCamera(camera, aspect);
    const float sphereExtent = single ? 1.f : 5.8f;
    const glm::vec3 sphereBox{sphereExtent, sphereExtent, 1.f};
    OrbitCamera subjectCamera;
    subjectCamera.frameBounds(-sphereBox, sphereBox, aspect);
    subjectCamera.setHomeAngles(0, 0);
    require(camera.position() == subjectCamera.position() && camera.target() == subjectCamera.target(),
            "Board must preserve the original sphere composition");
    if (!receiver) {
        require(camera.nearPlane() == subjectCamera.nearPlane() && camera.farPlane() == subjectCamera.farPlane(),
                "Board-free layout must keep the sphere depth range");
    }

    // Build the expected occupied box from the unit spheres and the same plane mesh used for drawing.
    auto low = -sphereBox;
    auto high = sphereBox;
    if (receiver) {
        for (const auto& vertex : makePlane(2.f).vertices) {
            const auto world = glm::vec3(layout.receiverModel() * glm::vec4(vertex.position, 1));
            low = glm::min(low, world);
            high = glm::max(high, world);
        }
    }
    require(low == layout.boundsLow() && high == layout.boundsHigh(), "Camera and shadow bounds must match geometry");
    const auto homeView = camera.view();
    const auto homeProjection = camera.projection(width, height);
    for (float yaw : {-140.f, -45.f, 0.f, 45.f, 135.f}) {
        camera.reset();
        camera.orbit(yaw, 24);
        camera.zoom(1);
        for (float x : {low.x, high.x}) for (float y : {low.y, high.y}) for (float z : {low.z, high.z}) {
            const float depth = -(camera.view() * glm::vec4(x, y, z, 1)).z;
            require(camera.nearPlane() < depth && depth < camera.farPlane(), "Orbit clips the layout box");
        }
    }
    camera.reset();
    require(camera.view() == homeView && camera.projection(width, height) == homeProjection,
            "Reset must restore the home pose and its depth range");
}
} // namespace

int main() {
    try {
        PbrLayout singleWithBoard{true, true};
        OrbitCamera camera;
        singleWithBoard.frameCamera(camera, 800.f / 600);
        camera.orbit(45, 0);
        checkReceiverPoint(camera, {-2.2f, 2.f, -1.6f}, 800, 600);
        checkReceiverPoint(camera, {-2.2f, 2.f, -1.6f}, 600, 900);
        camera.reset();
        camera.orbit(-40, 4);
        camera.zoom(1);
        checkReceiverPoint(camera, {2.2f, 2.f, -1.6f}, 1024, 768);
        for (bool single : {false, true}) for (bool receiver : {false, true}) {
            checkLayout(single, receiver, 800, 600);
            checkLayout(single, receiver, 600, 900);
        }
        checkSingleSphereSwitch(800, 600);
        checkSingleSphereSwitch(600, 900);
        std::cout << "PBR layout, receiver projection, orbit, zoom, reset and resize PASS\n";
    } catch (const std::exception& e) {
        std::cerr << "PBR camera test failure: " << e.what() << '\n';
        return 1;
    }
}
