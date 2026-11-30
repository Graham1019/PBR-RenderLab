#include "pbr_scene.hpp"

#include <imgui.h>
#include <glm/ext/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <stdexcept>

namespace renderlab {
namespace {

struct ViewOption { const char* key; const char* label; MaterialView mode; };
constexpr std::array views{
    ViewOption{"lit", "Lit / Combined", MaterialView::Lit},
    ViewOption{"diffuse", "Direct Diffuse", MaterialView::DirectDiffuse},
    ViewOption{"specular", "Direct Specular", MaterialView::DirectSpecular},
    ViewOption{"ibl-diffuse", "Diffuse IBL", MaterialView::IblDiffuse},
    ViewOption{"ibl-specular", "Specular IBL", MaterialView::IblSpecular},
    ViewOption{"f0", "F0 (linear reflectance)", MaterialView::F0},
    ViewOption{"base", "Base Color", MaterialView::BaseColor},
    ViewOption{"metallic", "Metallic", MaterialView::Metallic},
    ViewOption{"roughness", "Roughness", MaterialView::Roughness},
    ViewOption{"ao", "Ambient Occlusion", MaterialView::Occlusion},
    ViewOption{"emissive", "Emissive", MaterialView::Emissive},
    ViewOption{"normal", "Geometric World Normal", MaterialView::GeometricNormal},
    ViewOption{"mapped", "Mapped World Normal", MaterialView::MappedNormal},
    ViewOption{"uv", "UV0", MaterialView::UV0}
};

constexpr glm::vec3 gridBase{.80f, .32f, .12f};
constexpr auto sliders = ImGuiSliderFlags_AlwaysClamp;

} // namespace

MaterialView materialViewForKey(std::string_view key) {
    for (const auto& v : views) if (key == v.key) return v.mode;
    throw std::invalid_argument("Unknown material view: " + std::string(key));
}

void materialViewControls(MaterialView& view) {
    const auto selected = std::find_if(views.begin(), views.end(), [view](const auto& v) { return v.mode == view; });
    ImGui::SetNextItemWidth(200);
    if (ImGui::BeginCombo("View", selected == views.end() ? "Internal" : selected->label)) {
        for (const auto& v : views) {
            if (ImGui::Selectable(v.label, view == v.mode)) view = v.mode;
        }
        ImGui::EndCombo();
    }
}

glm::vec3 PbrScene::center(int row, int col) {
    return {(col - 2) * 2.4f, (row - 2) * 2.4f, 0};
}

PbrScene::PbrScene(const std::filesystem::path& assets, const std::optional<std::string>& initialView, float aspect)
    : program_(assets / "shaders"), sphere_(makeSphere(1.f, 96, 64)),
      view_(initialView ? materialViewForKey(*initialView) : MaterialView::Lit) {
    resetLayout(aspect);
}

void PbrScene::resetLayout(float aspect) {
    const auto size = glm::vec3(layoutRadius(), layoutRadius(), 1);
    camera.frameBounds(-size, size, aspect);
    camera.setHomeAngles(0, 0);
    lights = defaultLighting({}, layoutRadius());
}

void PbrScene::draw(int width, int height, const IblSettings& ibl) const {
    program_.begin(camera.view(), camera.projection(width, height), view_, false, lights, camera.position(), ibl);
    const auto drawSphere = [this](glm::vec3 position, glm::vec3 color, float m, float r) {
        program_.transform(glm::translate(glm::mat4(1), position), glm::mat3(1));
        program_.factors(glm::vec4(color, 1), {m, r, 1, 1}, glm::vec3(0), 0);
        sphere_.draw();
    };
    if (single_) drawSphere({}, base_, metallic_, roughness_);
    else {
        for (int row = 0; row < 5; ++row)
            for (int col = 0; col < 5; ++col)
                drawSphere(center(row, col), gridBase, .25f * row, .25f * col);
    }
    glUseProgram(0);
}

void PbrScene::controls(float aspect) {
    if (ImGui::Checkbox("Single test sphere", &single_)) resetLayout(aspect);
    materialViewControls(view_);
    if (single_) {
        ImGui::SliderFloat3("Linear base RGB", &base_.x, 0, 1, "%.3f", sliders);
        ImGui::SliderFloat("Metallic", &metallic_, 0, 1, "%.3f", sliders);
        ImGui::SliderFloat("Roughness", &roughness_, 0, 1, "%.3f", sliders);
        ImGui::Text("Raw r %.3f   BRDF r %.3f", roughness_, std::max(.1f, roughness_));
    } else {
        ImGui::TextUnformatted("Roughness   0 -> 1   left to right");
        ImGui::TextUnformatted("Metallic    0 -> 1   bottom to top");
        if (ImGui::TreeNode("Inspect grid sphere")) {
            ImGui::SliderInt("Row", &row_, 0, 4, "%d", sliders);
            ImGui::SliderInt("Column", &column_, 0, 4, "%d", sliders);
            ImGui::Text("Linear base RGB  %.2f  %.2f  %.2f", gridBase.r, gridBase.g, gridBase.b);
            ImGui::TreePop();
        }
        ImGui::Text("M %.2f   Raw r %.2f   BRDF r %.2f", row_ * .25f, column_ * .25f,
                    std::max(.1f, column_ * .25f));
    }
    if (ImGui::Button("Front camera (R)")) camera.reset();
    lightingControls(lights, {}, layoutRadius());
}

} // namespace renderlab
