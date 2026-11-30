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
    void draw(int width, int height, const IblSettings& ibl = {}, const ShadowSettings& shadow = {}) const;
    void drawDepth(const ShadowMap& shadow) const { model_->gpu.drawDepth(shadow); }
    glm::vec3 boundsLow() const { return model_->low; }
    glm::vec3 boundsHigh() const { return model_->high; }
    int verifyDisplayedFixture(int width, int height) const;

    OrbitCamera camera;
    Lighting lights;
    MaterialView view() const { return view_; }

private:
    struct Model {
        std::filesystem::path path;
        AssetData data;
        AssetGpu gpu;
        std::size_t primitives{}, vertices{}, triangles{}, geometricNormalFaces{};
        glm::vec3 low{}, high{};
        Model(const std::filesystem::path& path, const std::filesystem::path& shaderDir);
    };

    std::filesystem::path root_;
    std::vector<std::filesystem::path> choices_;
    std::unique_ptr<Model> model_;
    glm::vec3 lightCenter_{};
    float lightRadius_{};
    int selectedMaterial_{};
    MaterialView view_ = MaterialView::BaseColor;
    bool normalMap_ = true;
    std::string error_;
    void load(const std::filesystem::path& path, float aspect);
};

} // namespace renderlab
