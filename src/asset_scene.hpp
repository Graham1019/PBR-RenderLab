#pragma once

#include "asset_gpu.hpp"
#include "scene_math.hpp"

#include <filesystem>
#include <memory>
#include <optional>

namespace renderlab {

struct AssetScene {
    AssetScene(const std::filesystem::path& assets, const std::optional<std::filesystem::path>& model,
               const std::optional<std::string>& initialView, float aspect, bool normalMap = true);
    void controls(float aspect);
    // Build and validate the complete candidate before replacing the displayed model.
    void load(const std::filesystem::path& path, float aspect, std::uint64_t budget = modelSwitchBudget);
    const AssetStorage& storage() const { return model_->gpu.storage(); }
    const AssetMetadata& metadata() const { return model_->info; }
    void draw(int width, int height, const IblSettings& ibl = {}, const ShadowSettings& shadow = {},
              TemporalFrame* frame = nullptr) const;
    void drawDepth(const ShadowMap& shadow) const { model_->gpu.drawDepth(shadow); }
    glm::vec3 boundsLow() const { return model_->info.low; }
    glm::vec3 boundsHigh() const { return model_->info.high; }
    int verifyDisplayedFixture(int width, int height) const;

    OrbitCamera camera;
    Lighting lights;
    std::uint64_t revision() const { return revision_; }
    bool normalMapEnabled() const { return normalMap_; }
    void showLit() { if (view_ != MaterialView::Lit) { view_ = MaterialView::Lit; ++revision_; } }
    MaterialView view() const { return view_; }

private:
    struct Model {
        std::filesystem::path path;
        AssetGpu gpu;
        AssetMetadata info;
        Model(const std::filesystem::path& path, const std::filesystem::path& shaderDir,
              AssetData data, std::uint64_t oldBytes, std::uint64_t budget);
    };

    std::filesystem::path root_;
    std::vector<std::filesystem::path> choices_;
    std::unique_ptr<Model> model_;
    glm::vec3 lightCenter_{};
    float lightRadius_{};
    int selectedMaterial_{};
    std::uint64_t revision_{};
    MaterialView view_ = MaterialView::BaseColor;
    bool normalMap_ = true;
    std::string error_;
};

} // namespace renderlab
