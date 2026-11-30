#pragma once

#include "asset_gpu.hpp"
#include "scene_math.hpp"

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
    void draw(int width, int height, const IblSettings& ibl = {}, const ShadowSettings& shadow = {}) const;
    void drawDepth(const ShadowMap& shadow) const;
    glm::vec3 boundsLow() const;
    glm::vec3 boundsHigh() const;
    MaterialView view() const { return view_; }
    static glm::vec3 center(int row, int col);

    OrbitCamera camera;
    Lighting lights;

private:
    void resetLayout(float aspect);
    float layoutRadius() const { return single_ ? 1.f : 5.8f; }
    float extent() const { return layoutRadius() + (receiver_ ? 1.3f : 0.f); }
    glm::mat4 receiverModel() const;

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
