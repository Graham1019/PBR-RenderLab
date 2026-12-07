#pragma once

#include "asset_gpu.hpp"
#include "pbr_layout.hpp"

#include <optional>
#include <string_view>

namespace renderlab {

MaterialView materialViewForKey(std::string_view key);
bool materialViewControls(MaterialView& view);

class PbrScene {
public:
    PbrScene(const std::filesystem::path& assets, const std::optional<std::string>& initialView, float aspect,
             bool shadowReceiver = false, bool temporalDemo = false);
    void controls(float aspect);
    void setTime(double seconds);
    void setSingleSphere(bool single, float aspect);
    void draw(int width, int height, const IblSettings& ibl = {}, const ShadowSettings& shadow = {},
              TemporalFrame* frame = nullptr) const;
    void drawDepth(const ShadowMap& shadow) const;
    glm::vec3 boundsLow() const;
    glm::vec3 boundsHigh() const;
    bool temporalDemo() const { return cube_.has_value(); }
    std::uint64_t revision() const { return revision_; }
    void showLit() { if (view_ != MaterialView::Lit) { view_ = MaterialView::Lit; ++revision_; } }
    MaterialView view() const { return view_; }

    OrbitCamera camera;
    Lighting lights;

private:
    void resetLayout(float aspect);
    PbrLayout layout() const { return {single_, receiver_.has_value()}; }

    MaterialProgram program_;
    Mesh sphere_;
    std::optional<Mesh> receiver_;
    struct DemoInstance {
        int id;
        bool sphere;
        Transform pose;
        glm::vec3 base;
        float metallic, roughness;
    };
    void makeTemporalInstances();
    std::optional<Mesh> cube_;
    std::vector<DemoInstance> instances_;
    std::uint64_t revision_{};
    MaterialView view_;
    bool single_ = false;
    glm::vec3 base_{.80f, .32f, .12f};
    float metallic_ = .5f, roughness_ = .5f;
    int row_ = 2, column_ = 2;
};

} // namespace renderlab
