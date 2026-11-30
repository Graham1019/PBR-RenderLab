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
constexpr float receiverZ = -1.6f;
constexpr auto sliders = ImGuiSliderFlags_AlwaysClamp;

template<class Draw>
void visitSpheres(bool single, Draw&& draw) {
    const int first = single ? 2 : 0;
    const int end = single ? 3 : 5;
    for (int row = first; row < end; ++row) {
        for (int col = first; col < end; ++col) {
            const auto model = glm::translate(glm::mat4(1), PbrScene::center(row, col));
            draw(model, row, col);
        }
    }
}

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

PbrScene::PbrScene(const std::filesystem::path& assets, const std::optional<std::string>& initialView, float aspect,
                   bool shadowReceiver)
    : program_(assets / "shaders"), sphere_(makeSphere(1.f, 96, 64)),
      view_(initialView ? materialViewForKey(*initialView) : MaterialView::Lit) {
    if (shadowReceiver) receiver_.emplace(makePlane(2.f));
    resetLayout(aspect);
}

void PbrScene::resetLayout(float aspect) {
    const auto size = glm::vec3(layoutRadius(), layoutRadius(), 1);
    camera.frameBounds(-size, size, aspect);
    camera.setHomeAngles(0, 0);
    lights = defaultLighting({}, layoutRadius());
}

glm::vec3 PbrScene::boundsLow() const {
    return {-extent(), -extent(), receiver_ ? receiverZ : -1.f};
}

glm::vec3 PbrScene::boundsHigh() const {
    return {extent(), extent(), 1.f};
}

glm::mat4 PbrScene::receiverModel() const {
    // Map the local XZ plane and its +Y normal to a world XY board facing the camera (+Z).
    const float s = extent();
    return {{s, 0, 0, 0}, {0, 0, s, 0}, {0, -s, 0, 0}, {0, 0, receiverZ, 1}};
}

void PbrScene::draw(int width, int height, const IblSettings& ibl, const ShadowSettings& shadow) const {
    program_.begin(camera.view(), camera.projection(width, height), view_, false, lights, camera.position(), ibl, shadow);
    visitSpheres(single_, [&](const glm::mat4& model, int row, int col) {
        program_.transform(model, glm::mat3(1));
        program_.factors(glm::vec4(single_ ? base_ : gridBase, 1),
                         {single_ ? metallic_ : .25f * row, single_ ? roughness_ : .25f * col, 1, 1},
                         glm::vec3(0), 0);
        sphere_.draw();
    });
    if (receiver_) {
        const auto model = receiverModel();
        program_.transform(model, glm::transpose(glm::inverse(glm::mat3(model))));
        program_.factors(glm::vec4(.32f, .32f, .32f, 1.f), {0, .85f, 1, 1}, glm::vec3(0), 0);
        receiver_->draw();
    }
    glUseProgram(0);
}

void PbrScene::drawDepth(const ShadowMap& shadow) const {
    visitSpheres(single_, [&](const glm::mat4& model, int, int) { shadow.draw(sphere_, model); });
    if (receiver_) shadow.draw(*receiver_, receiverModel());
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
