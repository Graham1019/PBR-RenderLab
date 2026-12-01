#pragma once

#include "asset_gpu.hpp"
#include "pbr_layout.hpp"

#include <optional>
#include <string_view>

namespace renderlab {

MaterialView materialViewForKey(std::string_view key);
void materialViewControls(MaterialView& view);

class PbrScene {
public:
    PbrScene(const std::filesystem::path& assets, const std::optional<std::string>& initialView, float aspect,
             bool shadowReceiver = false);
    void controls(float aspect);
    void setSingleSphere(bool single, float aspect);
    void draw(int width, int height, const IblSettings& ibl = {}, const ShadowSettings& shadow = {}) const;
    void drawDepth(const ShadowMap& shadow) const;
    glm::vec3 boundsLow() const { return layout().boundsLow(); }
    glm::vec3 boundsHigh() const { return layout().boundsHigh(); }
    MaterialView view() const { return view_; }

    OrbitCamera camera;
    Lighting lights;

private:
    void resetLayout(float aspect);
    PbrLayout layout() const { return {single_, receiver_.has_value()}; }

    MaterialProgram program_;
    Mesh sphere_;
    std::optional<Mesh> receiver_;
    MaterialView view_;
    bool single_ = false;
    glm::vec3 base_{.80f, .32f, .12f};
    float metallic_ = .5f, roughness_ = .5f;
    int row_ = 2, column_ = 2;
};

} // namespace renderlab
