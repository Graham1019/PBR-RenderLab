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

template<class Draw>
void visitSpheres(bool single, Draw&& draw) {
    const int first = single ? 2 : 0;
    const int end = single ? 3 : 5;
    for (int row = first; row < end; ++row) {
        for (int col = first; col < end; ++col) {
            const auto model = glm::translate(glm::mat4(1), PbrLayout::center(row, col));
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

PbrScene::PbrScene(const std::filesystem::path& assets, const std::optional<std::string>& initialView, float aspect,
                   bool shadowReceiver, bool temporalDemo)
    : program_(assets / "shaders"), sphere_(makeSphere(PbrLayout::sphereRadius, 96, 64)),
      view_(initialView ? materialViewForKey(*initialView) : MaterialView::Lit) {
    if (temporalDemo) {
        cube_.emplace(makeCube(1.f));
        makeTemporalInstances();
    } else if (shadowReceiver) receiver_.emplace(makePlane(2.f));
    resetLayout(aspect);
}

void PbrScene::makeTemporalInstances() {
    // World-space centres in metres. IDs are part of the deterministic scene preset.
    instances_ = {
        {1, false, {{0, 0, -.82f}, {}, {7.4f, 4.0f, .12f}}, {.044f, .071f, .094f}, 0, .9f},
        {2, false, {{-2.32f, .8f, -.63f}, {0, 0, -26}, {.65f, 1.92f, .12f}}, {.91f, .90f, .80f}, 0, .85f},
        {3, false, {{0, .55f, .45f}, {}, {.68f, 1.68f, .18f}}, {.87f, .12f, .043f}, .12f, .35f},
        {4, false, {{-2.35f, -.98f, .1f}, {15, 30, -12}, {.83f, .83f, .83f}}, {.13f, .49f, .51f}, .45f, .24f},
        {5, true, {{-.18f, -1.04f, .07f}, {}, {.70f, .70f, .70f}}, {.96f, .70f, .32f}, 1, .13f},
        {6, true, {{2.05f, -1.04f, .07f}, {}, {.70f, .70f, .70f}}, {.96f, .70f, .32f}, 1, .60f}
    };
    // Subpixel-width ribs slant across a darker opaque backing plate.
    for (int i = 0; i < 18; ++i) {
        instances_.push_back({10 + i, false, {{-.84f + i * .22f, .77f, -.31f},
                             {0, 0, -6}, {.037f, 1.62f, .105f}}, {.85f, .83f, .69f}, 0, .78f});
    }
}

glm::vec3 PbrScene::boundsLow() const {
    return cube_ ? glm::vec3{-3.7f, -2.f, -.89f} : layout().boundsLow();
}
glm::vec3 PbrScene::boundsHigh() const {
    return cube_ ? glm::vec3{3.7f, 2.f, 1.55f} : layout().boundsHigh();
}

void PbrScene::resetLayout(float aspect) {
    if (cube_) {
        camera.frameBounds(boundsLow(), boundsHigh(), aspect);
        camera.setHomeAngles(0, 0);
        lights = defaultLighting({}, 3.7f);
        return;
    }
    layout().frameCamera(camera, aspect);
    lights = defaultLighting({}, layout().sphereExtent());
}

void PbrScene::setSingleSphere(bool single, float aspect) {
    if (cube_ || single == single_) return;
    single_ = single;
    resetLayout(aspect);
}

void PbrScene::draw(int width, int height, const IblSettings& ibl, const ShadowSettings& shadow) const {
    program_.begin(camera.view(), camera.projection(width, height), view_, false, lights, camera.position(), ibl, shadow);
    if (cube_) {
        for (const auto& item : instances_) {
            const auto model = item.pose.model();
            program_.transform(model, glm::transpose(glm::inverse(glm::mat3(model))));
            program_.factors(glm::vec4(item.base, 1), {item.metallic, item.roughness, 1, 1}, glm::vec3(0), 0);
            (item.sphere ? sphere_ : *cube_).draw();
        }
        glUseProgram(0);
        return;
    }
    visitSpheres(single_, [&](const glm::mat4& model, int row, int col) {
        program_.transform(model, glm::mat3(1));
        program_.factors(glm::vec4(single_ ? base_ : gridBase, 1),
                         {single_ ? metallic_ : .25f * row, single_ ? roughness_ : .25f * col, 1, 1},
                         glm::vec3(0), 0);
        sphere_.draw();
    });
    if (receiver_) {
        const auto model = layout().receiverModel();
        program_.transform(model, glm::transpose(glm::inverse(glm::mat3(model))));
        program_.factors(glm::vec4(.32f, .32f, .32f, 1.f), {0, .85f, 1, 1}, glm::vec3(0), 0);
        receiver_->draw();
    }
    glUseProgram(0);
}

void PbrScene::drawDepth(const ShadowMap& shadow) const {
    if (cube_) {
        for (const auto& item : instances_)
            shadow.draw(item.sphere ? sphere_ : *cube_, item.pose.model());
        return;
    }
    visitSpheres(single_, [&](const glm::mat4& model, int, int) { shadow.draw(sphere_, model); });
    if (receiver_) shadow.draw(*receiver_, layout().receiverModel());
}

void PbrScene::controls(float aspect) {
    if (cube_) {
        materialViewControls(view_);
        if (ImGui::Button("Front camera (R)")) camera.reset();
        lightingControls(lights, {}, 3.7f);
        return;
    }
    bool single = single_;
    if (ImGui::Checkbox("Single test sphere", &single)) setSingleSphere(single, aspect);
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
    lightingControls(lights, {}, layout().sphereExtent());
}

} // namespace renderlab
