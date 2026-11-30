#pragma once

#include "asset.hpp"
#include "gpu.hpp"

namespace renderlab {

enum class MaterialView {
    BaseColor, Metallic, Roughness, Occlusion, Emissive, GeometricNormal,
    MappedNormal, UV0, LinearBaseColor, Tangent, Bitangent, BaseAlpha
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
    AssetGpu(const std::filesystem::path& shaderDir, const AssetData& asset);
    void draw(const glm::mat4& view, const glm::mat4& projection,
              MaterialView mode, bool normalMapEnabled = true) const;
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
    ShaderProgram program_;
    ShaderProgram::Uniform viewProjection_, model_, normal_, mode_, applyNormal_;
    ShaderProgram::Uniform present_, baseColorFactor_, surface_, emissiveFactor_;
    std::vector<Texture2D> textures_;
    std::vector<Material> materials_;
    std::vector<std::vector<Primitive>> meshes_;
    std::vector<Instance> instances_;
};

} // namespace renderlab
