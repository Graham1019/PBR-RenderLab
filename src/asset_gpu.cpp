#include "asset_gpu.hpp"

#include <glm/matrix.hpp>

#include <algorithm>
#include <array>
#include <limits>
#include <map>
#include <sstream>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace renderlab {
namespace {

class UnpackState {
public:
    UnpackState() {
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &binding_);
        glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &buffer_);
        glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment_);
        glGetIntegerv(GL_UNPACK_ROW_LENGTH, &rowLength_);
        glGetIntegerv(GL_UNPACK_SKIP_ROWS, &skipRows_);
        glGetIntegerv(GL_UNPACK_SKIP_PIXELS, &skipPixels_);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
        glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    }
    ~UnpackState() {
        glPixelStorei(GL_UNPACK_SKIP_PIXELS, skipPixels_);
        glPixelStorei(GL_UNPACK_SKIP_ROWS, skipRows_);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, rowLength_);
        glPixelStorei(GL_UNPACK_ALIGNMENT, alignment_);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, static_cast<GLuint>(buffer_));
        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(binding_));
    }
    UnpackState(const UnpackState&) = delete;
    UnpackState& operator=(const UnpackState&) = delete;

private:
    GLint binding_{}, buffer_{}, alignment_{}, rowLength_{}, skipRows_{}, skipPixels_{};
};

bool needsMipmaps(int minFilter) {
    return minFilter == GL_NEAREST_MIPMAP_NEAREST || minFilter == GL_NEAREST_MIPMAP_LINEAR ||
           minFilter == GL_LINEAR_MIPMAP_NEAREST || minFilter == GL_LINEAR_MIPMAP_LINEAR;
}

constexpr std::uint64_t maxSceneTextureBytes = 512ull * 1024 * 1024;

// Includes each allocated mip level and each distinct color-space/sampler copy.
std::uint64_t storageBytes(const ImageData& image, int minFilter) {
    if (image.width < 1 || image.height < 1) throw std::runtime_error("Invalid texture dimensions: " + image.source);
    int width = image.width, height = image.height;
    std::uint64_t bytes{};
    do {
        const auto level = std::uint64_t(width) * std::uint64_t(height) * 4;
        if (level > maxSceneTextureBytes) throw std::runtime_error("Texture exceeds scene GPU budget: " + image.source);
        bytes += level;
        if ((width == 1 && height == 1) || !needsMipmaps(minFilter)) break;
        width = std::max(1, width / 2);
        height = std::max(1, height / 2);
    } while (true);
    return bytes;
}

} // namespace

Texture2D::Texture2D() {
    glGenTextures(1, &id_);
    if (!id_) throw std::runtime_error("glGenTextures failed");
}

Texture2D::Texture2D(const ImageData& image, ColorSpace space, const SamplerData& sampler)
    : Texture2D() {
    GLint limit{};
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &limit);
    if (image.width < 1 || image.height < 1 || image.width > limit || image.height > limit) {
        throw std::runtime_error("Invalid texture dimensions: " + image.source);
    }
    const auto width = static_cast<std::size_t>(image.width);
    const auto height = static_cast<std::size_t>(image.height);
    if (width > std::numeric_limits<std::size_t>::max() / 4 / height ||
        image.rgba.size() != width * height * 4) {
        throw std::runtime_error("Invalid RGBA8 byte count: " + image.source);
    }

    UnpackState restore;
    glBindTexture(GL_TEXTURE_2D, id_);
    const GLint format = space == ColorSpace::SRGB ? GL_SRGB8_ALPHA8 : GL_RGBA8;
    glTexImage2D(GL_TEXTURE_2D, 0, format, image.width, image.height, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, image.rgba.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, sampler.magFilter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, sampler.minFilter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, sampler.wrapS);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, sampler.wrapT);
    if (needsMipmaps(sampler.minFilter)) glGenerateMipmap(GL_TEXTURE_2D);
    const auto error = glGetError();
    if (error != GL_NO_ERROR) {
        std::ostringstream message;
        message << "Texture upload failed: " << image.source << ", GL error 0x" << std::hex << error;
        throw std::runtime_error(message.str());
    }
}

Texture2D::~Texture2D() {
    if (id_) glDeleteTextures(1, &id_);
}

Texture2D::Texture2D(Texture2D&& other) noexcept : id_(std::exchange(other.id_, 0)) {}

Texture2D& Texture2D::operator=(Texture2D&& other) noexcept {
    if (this != &other) {
        if (id_) glDeleteTextures(1, &id_);
        id_ = std::exchange(other.id_, 0);
    }
    return *this;
}

void Texture2D::bind(TextureSlot unit) const {
    if (!id_) throw std::logic_error("Cannot bind a moved-from texture");
    if (unit >= TextureSlot::Count) throw std::out_of_range("Invalid material texture unit");
    glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(unit));
    glBindTexture(GL_TEXTURE_2D, id_);
}

AssetGpu::AssetGpu(const std::filesystem::path& shaderDir, const AssetData& asset)
    : program_(shaderDir / "material.vert", shaderDir / "material.frag"),
      viewProjection_(program_.required("uViewProjection")), model_(program_.required("uModel")),
      normal_(program_.required("uNormalMatrix")), mode_(program_.required("uMode")),
      applyNormal_(program_.required("uApplyNormal")), present_(program_.required("uTextures")),
      baseColorFactor_(program_.required("uBaseColorFactor")), surface_(program_.required("uSurface")),
      emissiveFactor_(program_.required("uEmissiveFactor")) {
    constexpr std::array<const char*, slotCount> uniforms{
        "uBaseColor", "uMetallicRoughness", "uNormalMap", "uOcclusion", "uEmissive"
    };
    for (std::size_t slot = 0; slot < slotCount; ++slot) {
        program_.set(program_.required(uniforms[slot]), static_cast<int>(slot));
    }

    // Keys compare the decoded image identity and effective sampling parameters.
    using Key = std::tuple<std::size_t, ColorSpace, int, int, int, int>;
    std::map<Key, std::size_t> shared;
    std::uint64_t allocatedBytes{};
    for (const auto& source : asset.materials) {
        Material material{source.baseColorFactor,
                          {source.metallicFactor, source.roughnessFactor, source.normalScale, source.occlusionStrength},
                          source.emissiveFactor};
        for (std::size_t i = 0; i < slotCount; ++i) {
            if (!source.textures[i]) continue;
            const auto& binding = *source.textures[i];
            const auto& sampler = binding.sampler;
            const auto space = colorSpace(static_cast<TextureSlot>(i));
            const Key key{binding.image, space, sampler.minFilter, sampler.magFilter, sampler.wrapS, sampler.wrapT};
            const auto [entry, inserted] = shared.try_emplace(key, textures_.size());
            if (inserted) {
                const auto& image = asset.images.at(binding.image);
                allocatedBytes += storageBytes(image, sampler.minFilter);
                if (allocatedBytes > maxSceneTextureBytes)
                    throw std::runtime_error("Scene exceeds the 512 MiB texture budget at " + image.source);
                textures_.emplace_back(image, space, sampler);
            }
            material.textures[i] = entry->second;
            material.present |= 1 << i;
        }
        materials_.push_back(material);
    }
    for (const auto& source : asset.meshes) {
        auto& primitives = meshes_.emplace_back();
        for (const auto& primitive : source.primitives) {
            if (primitive.material >= materials_.size()) throw std::out_of_range("Unknown GPU primitive material");
            primitives.push_back({Mesh(primitive.geometry), primitive.material});
        }
    }
    for (const auto& node : asset.nodes) {
        if (!node.mesh) continue;
        if (*node.mesh >= meshes_.size()) throw std::out_of_range("Unknown GPU node mesh");
        instances_.push_back({node.world, glm::transpose(glm::inverse(glm::mat3(node.world))), *node.mesh});
    }
}

void AssetGpu::draw(const glm::mat4& view, const glm::mat4& projection,
                    MaterialView mode, bool normalMapEnabled) const {
    program_.use();
    program_.set(viewProjection_, projection * view);
    program_.set(mode_, static_cast<int>(mode));
    program_.set(applyNormal_, static_cast<int>(normalMapEnabled));
    for (const auto& instance : instances_) {
        program_.set(model_, instance.model);
        program_.set(normal_, instance.normal);
        for (const auto& primitive : meshes_[instance.mesh]) {
            const auto& material = materials_[primitive.material];
            program_.set(present_, material.present);
            program_.set(baseColorFactor_, material.baseColor);
            program_.set(surface_, material.surface);
            program_.set(emissiveFactor_, material.emissive);
            for (std::size_t i = 0; i < slotCount; ++i) {
                if (material.present & (1 << i)) textures_[material.textures[i]].bind(static_cast<TextureSlot>(i));
            }
            primitive.geometry.draw();
        }
    }

    for (std::size_t i = 0; i < slotCount; ++i) {
        glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(i));
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    glActiveTexture(GL_TEXTURE0);
    glUseProgram(0);
}

} // namespace renderlab
