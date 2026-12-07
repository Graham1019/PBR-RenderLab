#pragma once

#include "gpu.hpp"
#include "shadow_fit.hpp"

namespace renderlab {

class ShadowMap;

struct ShadowSettings {
    bool operator==(const ShadowSettings&) const = default;
    const ShadowMap* map{}; // Non-owning, valid for the submitted frame.
    bool enabled = false, pcf = true, preview = false;
    float bias = .001f;
    int resolution = 1024;
};

void shadowControls(ShadowSettings& settings);

class ShadowMap {
public:
    explicit ShadowMap(const std::filesystem::path& shaderDir);
    ~ShadowMap();
    ShadowMap(const ShadowMap&) = delete;
    ShadowMap& operator=(const ShadowMap&) = delete;
    ShadowMap(ShadowMap&&) noexcept;
    ShadowMap& operator=(ShadowMap&&) noexcept;

    void resize(int size);
    void begin(const glm::mat4& lightVP);
    void draw(const Mesh& mesh, const glm::mat4& model) const;
    void preview(int framebufferWidth, int framebufferHeight) const;

    GLuint depth() const;
    GLuint framebuffer() const;
    int resolution() const;
    const glm::mat4& matrix() const { return lightVP_; }

private:
    struct Storage;
    std::unique_ptr<Storage> storage_;
    ShaderProgram depthProgram_, previewProgram_;
    ShaderProgram::Uniform vp_, model_;
    VertexArray triangle_;
    glm::mat4 lightVP_{1};
};
} // namespace renderlab
