#include "asset_memory.hpp"

#include <algorithm>
#include <map>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace renderlab {

bool usesMipmaps(int minFilter) {
    // glTF/OpenGL NEAREST_MIPMAP_NEAREST through LINEAR_MIPMAP_LINEAR.
    return minFilter >= 9984 && minFilter <= 9987;
}

namespace {
std::uint64_t textureBytes(const ImageData& image, int filter) {
    if (image.width < 1 || image.height < 1)
        throw std::runtime_error("Invalid texture dimensions: " + image.source);
    int width = image.width, height = image.height;
    std::uint64_t sum{};
    while (true) {
        const auto level = std::uint64_t(width) * std::uint64_t(height) * 4;
        if (level > modelTextureBudget - sum)
            throw std::runtime_error("Texture exceeds scene GPU budget: " + image.source);
        sum += level;
        if ((width == 1 && height == 1) || !usesMipmaps(filter)) return sum;
        width = std::max(1, width / 2);
        height = std::max(1, height / 2);
    }
}
} // namespace

AssetUploadPlan planAssetUpload(const AssetData& asset, std::uint64_t oldBytes, std::uint64_t budget) {
    using Key = std::tuple<std::size_t, ColorSpace, int, int, int, int>;
    std::map<Key, std::size_t> shared;
    AssetUploadPlan plan;
    for (const auto& material : asset.materials) {
        auto& indices = plan.materialTextures.emplace_back();
        for (std::size_t i = 0; i < indices.size(); ++i) {
            if (!material.textures[i]) continue;
            const auto& binding = *material.textures[i];
            const auto space = colorSpace(static_cast<TextureSlot>(i));
            const auto& s = binding.sampler;
            const auto [entry, inserted] = shared.try_emplace(
                Key{binding.image, space, s.minFilter, s.magFilter, s.wrapS, s.wrapT}, plan.textures.size());
            if (inserted) {
                const auto& image = asset.images.at(binding.image);
                const auto bytes = textureBytes(image, s.minFilter);
                if (bytes > modelTextureBudget - plan.storage.textureBytes)
                    throw std::runtime_error("Scene exceeds the 512 MiB texture budget at " + image.source);
                plan.storage.textureBytes += bytes;
                plan.textures.push_back({binding, space});
            }
            indices[i] = entry->second;
        }
    }
    for (const auto& mesh : asset.meshes) {
        for (const auto& p : mesh.primitives) {
            plan.storage.vertexBytes += p.geometry.vertices.size() * sizeof(Vertex);
            plan.storage.indexBytes += p.geometry.indices.size() * sizeof(std::uint32_t);
        }
    }
    if (oldBytes > budget || plan.storage.total() > budget - oldBytes)
        throw std::runtime_error("Asset switch GPU budget exceeded: old=" + std::to_string(oldBytes) +
                                 " candidate=" + std::to_string(plan.storage.total()) +
                                 " budget=" + std::to_string(budget) + " bytes");
    return plan;
}

std::uint64_t assetPayloadCapacity(const AssetData& asset) {
    std::uint64_t bytes{};
    for (const auto& image : asset.images) bytes += image.rgba.capacity();
    for (const auto& mesh : asset.meshes) {
        for (const auto& p : mesh.primitives) {
            bytes += p.geometry.vertices.capacity() * sizeof(Vertex);
            bytes += p.geometry.indices.capacity() * sizeof(std::uint32_t);
        }
    }
    return bytes;
}

AssetMetadata takeAssetMetadata(AssetData&& uploaded) {
    AssetMetadata meta;
    meta.low = uploaded.worldLow;
    meta.high = uploaded.worldHigh;
    meta.meshes = uploaded.meshes.size();
    meta.nodes = uploaded.nodes.size();
    meta.releasedPayload = assetPayloadCapacity(uploaded);
    meta.materials = std::move(uploaded.materials);
    for (const auto& image : uploaded.images)
        meta.imageSizes.emplace_back(image.width, image.height);
    for (const auto& mesh : uploaded.meshes) {
        for (const auto& p : mesh.primitives) {
            ++meta.primitives;
            meta.vertices += p.geometry.vertices.size();
            meta.triangles += p.geometry.indices.size() / 3;
            meta.geometricNormalFaces += p.geometricNormalFaces;
        }
    }
    uploaded = AssetData{};
    return meta;
}
} // namespace renderlab
