#pragma once

#include "asset.hpp"

namespace renderlab {

inline constexpr std::uint64_t modelSwitchBudget = 640ull * 1024 * 1024;
inline constexpr std::uint64_t modelTextureBudget = 512ull * 1024 * 1024;

// Requested texture mip storage and buffer lengths, excluding driver-private storage.
struct AssetStorage {
    std::uint64_t textureBytes{}, vertexBytes{}, indexBytes{};
    std::uint64_t total() const { return textureBytes + vertexBytes + indexBytes; }
};

struct AssetUploadPlan {
    struct Texture { TextureBinding source; ColorSpace space; };
    std::vector<Texture> textures;
    std::vector<std::array<std::size_t, static_cast<std::size_t>(TextureSlot::Count)>> materialTextures;
    AssetStorage storage;
};

bool usesMipmaps(int minFilter);
AssetUploadPlan planAssetUpload(const AssetData& asset, std::uint64_t oldBytes = 0,
                               std::uint64_t budget = modelSwitchBudget);
std::uint64_t assetPayloadCapacity(const AssetData& asset);

// Retained by the inspector after upload. No CPU vertex, index, node or texel arrays.
struct AssetMetadata {
    std::vector<MaterialData> materials;
    std::vector<glm::ivec2> imageSizes;
    std::size_t meshes{}, nodes{}, primitives{}, vertices{}, triangles{}, geometricNormalFaces{};
    glm::vec3 low{}, high{};
    std::uint64_t releasedPayload{};
};
AssetMetadata takeAssetMetadata(AssetData&& uploaded);

} // namespace renderlab
