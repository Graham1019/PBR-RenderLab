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
    PbrScene(const std::filesystem::path& assets, const std::optional<std::string>& initialView, float aspect);
    void controls(float aspect);
    void draw(int width, int height, const IblSettings& ibl = {}) const;
    MaterialView view() const { return view_; }
    static glm::vec3 center(int row, int col);

    OrbitCamera camera;
    Lighting lights;

private:
    void resetLayout(float aspect);
    float layoutRadius() const { return single_ ? 1.f : 5.8f; }

    MaterialProgram program_;
    Mesh sphere_;
    MaterialView view_;
    bool single_ = false;
    glm::vec3 base_{.80f, .32f, .12f};
    float metallic_ = .5f, roughness_ = .5f;
    int row_ = 2, column_ = 2;
};

} // namespace renderlab
