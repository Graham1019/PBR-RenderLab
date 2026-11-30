#pragma once

#include "geometry.hpp"

#include <glm/mat4x4.hpp>
#include <glm/vec4.hpp>

#include <array>
#include <filesystem>
#include <optional>
#include <string>

namespace renderlab {

// Slots determine both channel interpretation and texture storage format.
enum class TextureSlot : std::size_t { BaseColor, MetallicRoughness, Normal, Occlusion, Emissive, Count };
enum class ColorSpace { Linear, SRGB };
constexpr ColorSpace colorSpace(TextureSlot slot) {
    return slot == TextureSlot::BaseColor || slot == TextureSlot::Emissive ? ColorSpace::SRGB : ColorSpace::Linear;
}
struct SamplerData {
    int minFilter = 9987, magFilter = 9729, wrapS = 10497, wrapT = 10497;
    bool operator==(const SamplerData&) const = default;
};
struct TextureBinding {
    std::size_t image{};
    SamplerData sampler;
};
struct MaterialData {
    std::string name;
    glm::vec4 baseColorFactor{1.0f};
    float metallicFactor = 1, roughnessFactor = 1, normalScale = 1, occlusionStrength = 1;
    glm::vec3 emissiveFactor{0.0f};
    std::array<std::optional<TextureBinding>, static_cast<std::size_t>(TextureSlot::Count)> textures{};
    const auto& texture(TextureSlot slot) const { return textures.at(static_cast<std::size_t>(slot)); }
};
struct ImageData {
    std::string source;
    int width{}, height{};
    std::vector<std::uint8_t> rgba;
};
struct PrimitiveData {
    MeshData geometry;
    std::size_t material{};
    std::size_t geometricNormalFaces{}; // Supplied tangents on faces without a UV gradient.
};
struct ImportedMesh {
    std::string name;
    std::vector<PrimitiveData> primitives;
};
struct AssetNode {
    std::string name;
    std::optional<std::size_t> parent, mesh;
    glm::mat4 local{1}, world{1};
};
struct AssetData {
    std::vector<ImportedMesh> meshes;
    std::vector<AssetNode> nodes; // Selected scene, parents precede children.
    std::vector<MaterialData> materials;
    std::vector<ImageData> images;
    glm::vec3 worldLow{}, worldHigh{}; // Validated aggregate bounds for the selected imported scene.
};

AssetData importAsset(const std::filesystem::path& path);

} // namespace renderlab
