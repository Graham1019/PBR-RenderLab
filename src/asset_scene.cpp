#include "asset_scene.hpp"
#include "path_text.hpp"
#include "pbr_scene.hpp"

#include <imgui.h>
#include <glm/common.hpp>
#include <algorithm>
#include <array>
#include <iostream>
#include <limits>

namespace renderlab {
AssetScene::Model::Model(const std::filesystem::path& file, const std::filesystem::path& shaders)
    : path(file), data(importAsset(file)), gpu(shaders, data) {
    low = data.worldLow;
    high = data.worldHigh;
    for (const auto& mesh : data.meshes) {
        for (const auto& p : mesh.primitives) {
            ++primitives;
            geometricNormalFaces += p.geometricNormalFaces;
            vertices += p.geometry.vertices.size();
            triangles += p.geometry.indices.size() / 3;
        }
    }
    std::cout << "model=" << utf8Text(path) << " nodes=" << data.nodes.size()
              << " meshes=" << data.meshes.size() << " primitives=" << primitives
              << " vertices=" << vertices << " triangles=" << triangles
              << " materials=" << data.materials.size() << " images=" << data.images.size()
              << " gpuTextures=" << gpu.textureCount() << " geometricNormalFaces=" << geometricNormalFaces << std::endl;
}

void AssetScene::load(const std::filesystem::path& path, float aspect) {
    auto next = std::make_unique<Model>(path, root_ / "shaders");
    OrbitCamera nextCamera;
    nextCamera.frameBounds(next->low, next->high, aspect);
    const auto center = nextCamera.target();
    const float radius = 0.5f * glm::length(next->high - next->low);
    const auto nextLights = defaultLighting(center, radius);
    model_ = std::move(next);
    lightCenter_ = center;
    lightRadius_ = radius;
    lights = nextLights;
    camera = nextCamera;
    selectedMaterial_ = 0;
    error_.clear();
}

AssetScene::AssetScene(const std::filesystem::path& assets, const std::optional<std::filesystem::path>& model,
                       const std::optional<std::string>& initialView, float aspect, bool normalMap) : root_(assets), normalMap_(normalMap) {
    choices_ = {assets / "models/WaterBottle/WaterBottle.glb", assets / "models/diagnostic/diagnostic.gltf"};
    const auto path = model ? std::filesystem::absolute(*model) : choices_.front();
    if (std::find(choices_.begin(), choices_.end(), path) == choices_.end()) choices_.push_back(path);
    if (initialView) view_ = materialViewForKey(*initialView);
    load(path, aspect);
}

void AssetScene::draw(int width, int height, const IblSettings& ibl, const ShadowSettings& shadow) const {
    model_->gpu.draw(camera.view(), camera.projection(width, height), view_, normalMap_, lights, camera.position(),
                     ibl, shadow);
}

int AssetScene::verifyDisplayedFixture(int width, int height) const {
    if (view_ != MaterialView::BaseColor) return 0;
    std::error_code ec;
    const auto fixture = root_ / "models/diagnostic";
    if (!std::filesystem::equivalent(model_->path, fixture / "diagnostic.glb", ec) &&
        !std::filesystem::equivalent(model_->path, fixture / "diagnostic.gltf", ec)) return 0;
    // Known world points from the generated file, independent of imported node matrices.
    // Read the already rendered user scene, including its normal perspective camera.
    struct Sample { glm::vec3 point; std::array<int,3> rgb; };
    const Sample samples[] = {
        {{-.7f,.25f,0}, {128,44,102}}, {{-.3f,.25f,0}, {224,20,48}},
        {{-.7f,-.25f,0}, {32,116,30}}, {{-.3f,-.25f,0}, {64,68,120}},
        {{.3f,.25f,0}, {137,188,225}}, {{.1f,.8f,0}, {137,188,225}}
    };
    const auto vp = camera.projection(width, height) * camera.view();
    glReadBuffer(GL_BACK);
    for (const auto& s : samples) {
        const auto clip = vp * glm::vec4(s.point, 1);
        const auto uv = glm::vec2(clip) / clip.w * .5f + .5f;
        std::array<GLubyte,4> c{};
        glReadPixels(static_cast<int>(uv.x*width), static_cast<int>(uv.y*height), 1, 1,
                     GL_RGBA, GL_UNSIGNED_BYTE, c.data());
        for (int i = 0; i < 3; ++i)
            if (std::abs(c[i]-s.rgb[i]) > 3) throw std::runtime_error("Displayed fixture pixel differs");
    }
    std::cout << "fitted-camera imported fixture pixels=6 PASS\n";
    return 6;
}

void AssetScene::controls(float aspect) {
    ImGui::SetNextItemWidth(200);
    if (ImGui::BeginCombo("Model", utf8Text(model_->path.filename()).c_str())) {
        for (const auto& path : choices_) {
            // A user-supplied file may share the name of a bundled model.
            const auto label = path == choices_.back() && choices_.size() > 2 ? utf8Text(path) : utf8Text(path.filename());
            if (!ImGui::Selectable(label.c_str(), path == model_->path)) continue;
            try { load(path, aspect); }
            catch (const std::exception& e) { error_ = e.what(); }
        }
        ImGui::EndCombo();
    }
    if (!error_.empty()) ImGui::TextWrapped("%s", error_.c_str());
    materialViewControls(view_);
    if (usesLightingPass(view_)) lightingControls(lights, lightCenter_, lightRadius_);
    ImGui::Checkbox("Enable normal map", &normalMap_);
    if (ImGui::Button("Reset camera (R)")) camera.reset();
    const auto& model = *model_;
    ImGui::Text("%zu meshes / %zu primitives / %zu nodes", model.data.meshes.size(), model.primitives,
                model.data.nodes.size());
    ImGui::Text("%zu vertices / %zu triangles", model.vertices, model.triangles);
    ImGui::Text("%zu materials / %zu images / %zu textures", model.data.materials.size(),
                model.data.images.size(), model.gpu.textureCount());
    if (model.geometricNormalFaces)
        ImGui::Text("%zu degenerate-UV faces use geometric normals", model.geometricNormalFaces);
    if (ImGui::CollapsingHeader("Material inputs")) {
        if (model.data.materials.size() > 1)
            ImGui::SliderInt("Material index", &selectedMaterial_, 0, static_cast<int>(model.data.materials.size()) - 1);
        const auto& m = model.data.materials.at(selectedMaterial_);
        ImGui::TextUnformatted(m.name.c_str());
        ImGui::Text("Base factor %.2f %.2f %.2f %.2f", m.baseColorFactor.r, m.baseColorFactor.g,
                    m.baseColorFactor.b, m.baseColorFactor.a);
        ImGui::Text("Metallic %.2f   Roughness factor %.2f", m.metallicFactor, m.roughnessFactor);
        ImGui::TextUnformatted("BRDF roughness = max(0.1, texture G x factor)");
        ImGui::Text("Normal scale %.2f   AO strength %.2f", m.normalScale, m.occlusionStrength);
        ImGui::Text("Emissive %.2f %.2f %.2f", m.emissiveFactor.r, m.emissiveFactor.g, m.emissiveFactor.b);
        constexpr std::array labels{"Base", "Metal/Rough", "Normal", "AO", "Emissive"};
        for (std::size_t i = 0; i < labels.size(); ++i) {
            const auto slot = static_cast<TextureSlot>(i);
            if (const auto& t = m.texture(slot)) {
                const auto& image = model.data.images.at(t->image);
                ImGui::Text("%s: %d x %d %s", labels[i], image.width, image.height,
                            colorSpace(slot) == ColorSpace::SRGB ? "sRGB" : "Linear");
            } else ImGui::Text("%s: absent", labels[i]);
        }
    }
}

} // namespace renderlab
