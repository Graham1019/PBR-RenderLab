#include "lighting.hpp"

#include <imgui.h>
#include <glm/common.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace renderlab {
namespace {

constexpr float maxIncident = 64.f;

float maxIntensity(float minDistance) {
    return maxIncident * minDistance * minDistance;
}

bool inRange(glm::vec3 v, float low, float high) {
    return glm::all(glm::greaterThanEqual(v, glm::vec3(low))) &&
           glm::all(glm::lessThanEqual(v, glm::vec3(high)));
}

float peakChannel(glm::vec3 color) {
    return std::max({color.r, color.g, color.b});
}

constexpr auto sliders = ImGuiSliderFlags_AlwaysClamp;

bool colorControls(glm::vec3& color) {
    return ImGui::SliderFloat3("Linear RGB", &color.x, 0, 1, "%.2f", sliders);
}

} // namespace

void Lighting::validate() const {
    if (!(directional.intensity >= 0 && directional.intensity <= maxIncident) ||
        !inRange(directional.color, 0, 1) || !inRange(directional.direction, -1.e7f, 1.e7f))
        throw std::invalid_argument("Invalid directional light: finite direction, linear RGB [0,1], intensity [0,64] required");
    for (const auto& p : points) {
        if (!inRange(p.position, -1.e7f, 1.e7f) || !inRange(p.color, 0, 1) ||
            !(p.minDistance >= 1.e-6f && p.minDistance <= 1.e6f &&
              p.intensity >= 0 && p.intensity <= maxIntensity(p.minDistance)))
            throw std::invalid_argument("Invalid point light: check position, linear RGB, minimum distance and intensity limit");
    }
}

bool Lighting::needsFloat32() const {
    validate();
    double incident = directional.enabled ? directional.intensity * static_cast<double>(peakChannel(directional.color)) : 0;
    for (const auto& p : points) {
        if (p.enabled) incident += peakChannel(p.color) * static_cast<double>(p.intensity) /
                                   (static_cast<double>(p.minDistance) * p.minDistance);
    }
    // D <= 1/(pi*alpha^2), Vis*NdotL <= 0.5/alpha. Emissive is at most 1.
    constexpr double minAlpha = .01;
    constexpr double directBound = (1 + .5 / (minAlpha * minAlpha * minAlpha)) / std::numbers::pi;
    return 1 + incident * directBound > 65000;
}

Lighting defaultLighting(glm::vec3 center, float radius) {
    if (!(radius > 0 && std::isfinite(radius))) throw std::invalid_argument("Invalid light layout radius");
    Lighting result;
    result.directional = {true, {.38f, -.48f, -1.f}, {1.f, .96f, .90f}, 2.6f};
    constexpr std::array<glm::vec3, 4> offsets{{
        {-1.08f, .75f, 1.35f}, {1.15f, -.05f, 1.10f}, {.3f, 1.35f, -.5f}, {-.65f, -1.2f, .8f}
    }};
    constexpr std::array<glm::vec3, 4> colors{{
        {1.f, .94f, .84f}, {.78f, .87f, 1.f}, {1.f, .90f, .80f}, {1.f, 1.f, 1.f}
    }};
    for (std::size_t i = 0; i < result.points.size(); ++i) {
        result.points[i] = {i < 2, center + offsets[i] * radius, colors[i],
                            (i == 0 ? 5.f : 3.f) * radius * radius, .5f * radius};
    }
    result.validate();
    return result;
}

bool lightingControls(Lighting& lights, glm::vec3 center, float radius) {
    int active = lights.directional.enabled ? 1 : 0;
    for (const auto& p : lights.points) active += p.enabled ? 1 : 0;
    ImGui::Text("Direct lights: %d / 5", active);
    if (!ImGui::CollapsingHeader("Direct lights")) return false;
    bool changed = false;
    if (ImGui::Button("All lights off")) {
        changed = true;
        lights.directional.enabled = false;
        for (auto& p : lights.points) p.enabled = false;
    }
    ImGui::SameLine();
    if (ImGui::Button("Restore default lights")) {
        lights = defaultLighting(center, radius);
        changed = true;
    }
    auto& sun = lights.directional;
    if (ImGui::TreeNode("Directional light")) {
        changed |= ImGui::Checkbox("Enabled", &sun.enabled);
        changed |= ImGui::SliderFloat3("Ray direction", &sun.direction.x, -1, 1, "%.2f", sliders);
        changed |= colorControls(sun.color);
        changed |= ImGui::SliderFloat("Intensity", &sun.intensity, 0, maxIncident, "%.2f", sliders);
        ImGui::TreePop();
    }
    for (std::size_t i = 0; i < lights.points.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        if (ImGui::TreeNode("Point", "Point light %d", static_cast<int>(i + 1))) {
            auto& p = lights.points[i];
            changed |= ImGui::Checkbox("Enabled", &p.enabled);
            auto offset = p.position - center;
            if (ImGui::SliderFloat3("Offset from center (m)", &offset.x, -3 * radius, 3 * radius, "%.6g", sliders)) {
                p.position = center + offset;
                changed = true;
            }
            ImGui::Text("World position (m): %.5g  %.5g  %.5g", p.position.x, p.position.y, p.position.z);
            changed |= colorControls(p.color);
            // Relative slider keeps small models editable. Show the exact units used by the shader.
            const float limit = maxIntensity(p.minDistance);
            float fraction = p.intensity / limit;
            if (ImGui::SliderFloat("Intensity / limit", &fraction, 0, 1, "%.4f", sliders)) {
                p.intensity = limit * fraction;
                changed = true;
            }
            ImGui::Text("Intensity %.5g / %.5g, near guard %.5g m", p.intensity, limit, p.minDistance);
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
    return changed;
}

} // namespace renderlab
