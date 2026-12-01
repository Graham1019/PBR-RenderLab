#pragma once

#include "gpu.hpp"

namespace renderlab {

class Environment;

// The renderer owns the baked environment for the entire frame loop.
struct IblSettings {
    bool operator==(const IblSettings&) const = default;
    const Environment* environment{};
    bool direct = true;
    bool diffuse = true;
    bool specular = true;
    bool background = true;
    float intensity = 1.f;
    float rotationDegrees = 0.f;

    glm::mat3 worldToEnvironment() const;
};

void iblControls(IblSettings& settings);

class EnvironmentBackground {
public:
    explicit EnvironmentBackground(const std::filesystem::path& shaders);
    // Draw immediately after HdrTarget::begin(), before any geometry.
    void draw(const IblSettings& settings, const glm::mat4& view, const glm::mat4& projection) const;

private:
    ShaderProgram program_;
    ShaderProgram::Uniform inverseProjection_, eyeToEnvironment_, intensity_;
    VertexArray triangle_;
};

} // namespace renderlab
