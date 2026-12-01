#pragma once

#include "asset_memory.hpp"
#include "gpu.hpp"
#include "lighting.hpp"
#include "ibl_lighting.hpp"
#include "shadow.hpp"
#include "temporal_frame.hpp"

namespace renderlab {

enum class MaterialView {
    BaseColor, Metallic, Roughness, Occlusion, Emissive, GeometricNormal,
    MappedNormal, UV0, LinearBaseColor, Tangent, Bitangent, BaseAlpha,
    Lit, DirectDiffuse, DirectSpecular, F0, IblDiffuse, IblSpecular
};

constexpr bool usesLightingPass(MaterialView mode) {
    return mode == MaterialView::Lit || mode == MaterialView::DirectDiffuse || mode == MaterialView::DirectSpecular ||
           mode == MaterialView::IblDiffuse || mode == MaterialView::IblSpecular;
}

// The same material and light uniforms serve imported primitives, procedural spheres and probes.
class MaterialProgram {
public:
    explicit MaterialProgram(const std::filesystem::path& shaderDir);
    void begin(const glm::mat4& view, const glm::mat4& projection, MaterialView mode,
               bool normalMapEnabled, const Lighting& lights, glm::vec3 eye, const IblSettings& ibl = {},
               const ShadowSettings& shadow = {}, TemporalFrame* frame = nullptr) const;
    void transform(const glm::mat4& model, const glm::mat3& normal,
                   TemporalFrame* frame = nullptr, std::size_t instanceId = 0) const;
    void factors(glm::vec4 base, glm::vec4 surface, glm::vec3 emissive, int textures) const;

private:
    ShaderProgram program_;
    ShaderProgram::Uniform viewProjection_, model_, normal_, mode_, applyNormal_;
    ShaderProgram::Uniform temporal_, previousModel_, previousView_, previousViewProjection_, view_, jitter_, known_;
    ShaderProgram::Uniform present_, baseColorFactor_, surface_, emissiveFactor_;
    ShaderProgram::Uniform eye_, direction_, directionalRGB_;
    ShaderProgram::Uniform environmentWeights_, worldToEnvironment_;
    ShaderProgram::Uniform lightVP_, shadowMode_, shadowBias_;
    struct PointUniforms { ShaderProgram::Uniform positionNear, rgb; };
    std::vector<PointUniforms> points_;
};

class Texture2D {
public:
    Texture2D(const ImageData& image, ColorSpace space, const SamplerData& sampler);
    ~Texture2D();
    Texture2D(const Texture2D&) = delete;
    Texture2D& operator=(const Texture2D&) = delete;
    Texture2D(Texture2D&& other) noexcept;
    Texture2D& operator=(Texture2D&& other) noexcept;

    // Material slots occupy units 0..4. Leaves the requested unit active.
    void bind(TextureSlot unit) const;

private:
    Texture2D();
    GLuint id_{};
};

// Owns every uploaded resource. The CPU import may be released immediately afterwards.
class AssetGpu {
public:
    AssetGpu(const std::filesystem::path& shaderDir, const AssetData& asset,
             std::uint64_t oldBytes = 0, std::uint64_t budget = modelSwitchBudget);
    const AssetStorage& storage() const { return storage_; }
    void draw(const glm::mat4& view, const glm::mat4& projection,
              MaterialView mode, bool normalMapEnabled = true,
              const Lighting& lights = {}, glm::vec3 eye = {}, const IblSettings& ibl = {},
              const ShadowSettings& shadow = {}, TemporalFrame* frame = nullptr) const;
    void drawDepth(const ShadowMap& shadow) const;
    std::size_t textureCount() const { return textures_.size(); }

private:
    static constexpr std::size_t slotCount = static_cast<std::size_t>(TextureSlot::Count);
    struct Material {
        glm::vec4 baseColor, surface;
        glm::vec3 emissive;
        int present{};
        std::array<std::size_t, slotCount> textures{};
    };
    struct Primitive {
        Mesh geometry;
        std::size_t material;
    };
    struct Instance {
        glm::mat4 model;
        glm::mat3 normal;
        std::size_t mesh;
    };
    AssetGpu(const std::filesystem::path& shaderDir, const AssetData& asset, const AssetUploadPlan& plan);
    AssetStorage storage_;
    MaterialProgram program_;
    std::vector<Texture2D> textures_;
    std::vector<Material> materials_;
    std::vector<std::vector<Primitive>> meshes_;
    std::vector<Instance> instances_;
};

} // namespace renderlab
