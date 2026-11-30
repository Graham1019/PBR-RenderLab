#include "asset_gpu.hpp"
#include "environment.hpp"

#include <glm/matrix.hpp>

#include <algorithm>
#include <array>
#include <cmath>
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

MaterialProgram::MaterialProgram(const std::filesystem::path& shaderDir)
    : program_(shaderDir / "material.vert", shaderDir / "material.frag"),
      viewProjection_(program_.required("uViewProjection")), model_(program_.required("uModel")),
      normal_(program_.required("uNormalMatrix")), mode_(program_.required("uMode")),
      applyNormal_(program_.required("uApplyNormal")), present_(program_.required("uTextures")),
      baseColorFactor_(program_.required("uBaseColorFactor")), surface_(program_.required("uSurface")),
      emissiveFactor_(program_.required("uEmissiveFactor")), eye_(program_.required("uEye")),
      direction_(program_.required("uDirection")), directionalRGB_(program_.required("uDirectionalRGB")),
      environmentWeights_(program_.required("uEnvironmentWeights")),
      worldToEnvironment_(program_.required("uWorldToEnvironment")),
      lightVP_(program_.required("uLightVP")), shadowMode_(program_.required("uShadowMode")),
      shadowBias_(program_.required("uShadowBias")) {
    constexpr std::array uniforms{
        "uBaseColor", "uMetallicRoughness", "uNormalMap", "uOcclusion", "uEmissive"
    };
    for (std::size_t slot = 0; slot < uniforms.size(); ++slot) {
        program_.set(program_.required(uniforms[slot]), static_cast<int>(slot));
    }

    // Samplers of different texture targets must always use separate units, including disabled views.
    program_.set(program_.required("uIrradiance"), 5);
    program_.set(program_.required("uPrefilter"), 6);
    program_.set(program_.required("uBrdfLut"), 7);
    program_.set(program_.required("uShadowDepth"), 9);

    points_.reserve(Lighting::pointCount);
    for (std::size_t i = 0; i < Lighting::pointCount; ++i) {
        const auto suffix = "[" + std::to_string(i) + "]";
        points_.push_back({program_.required(("uPointPositionNear" + suffix).c_str()),
                           program_.required(("uPointRGB" + suffix).c_str())});
    }
}

void MaterialProgram::begin(const glm::mat4& view, const glm::mat4& projection, MaterialView mode,
                            bool normalMapEnabled, const Lighting& lights, glm::vec3 eye,
                            const IblSettings& ibl, const ShadowSettings& shadow) const {
    program_.use();
    program_.set(viewProjection_, projection * view);
    program_.set(mode_, static_cast<int>(mode));
    program_.set(applyNormal_, static_cast<int>(normalMapEnabled));
    if (!usesLightingPass(mode)) return;
    lights.validate();
    if (!(std::isfinite(eye.x) && std::isfinite(eye.y) && std::isfinite(eye.z)))
        throw std::invalid_argument("Direct lighting requires a finite eye position");
    glm::vec3 weights(0);
    if (ibl.environment) {
        program_.set(worldToEnvironment_, ibl.worldToEnvironment());
        weights = {ibl.diffuse ? ibl.intensity : 0.f, ibl.specular ? ibl.intensity : 0.f,
                   static_cast<float>(ibl.environment->levels() - 1)};
        glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
        glActiveTexture(GL_TEXTURE5);
        glBindTexture(GL_TEXTURE_CUBE_MAP, ibl.environment->irradiance());
        glActiveTexture(GL_TEXTURE6);
        glBindTexture(GL_TEXTURE_CUBE_MAP, ibl.environment->prefiltered());
        glActiveTexture(GL_TEXTURE7);
        glBindTexture(GL_TEXTURE_2D, ibl.environment->lut());
        glActiveTexture(GL_TEXTURE0);
    }
    program_.set(environmentWeights_, weights);
    program_.set(eye_, eye);
    const auto& sun = lights.directional;
    const bool sampleShadow = shadow.enabled && shadow.map && sun.enabled && ibl.direct;
    program_.set(shadowMode_, sampleShadow ? (shadow.pcf ? 2 : 1) : 0);
    if (sampleShadow) {
        if (!(shadow.bias >= 0.f && shadow.bias <= 1.f) || !shadow.map->depth())
            throw std::invalid_argument("Shadow sampling requires a depth texture and a normalized bias in [0,1]");
        program_.set(lightVP_, shadow.map->matrix());
        program_.set(shadowBias_, shadow.bias);
        glActiveTexture(GL_TEXTURE9);
        glBindTexture(GL_TEXTURE_2D, shadow.map->depth());
        glActiveTexture(GL_TEXTURE0);
    }
    program_.set(direction_, sun.direction);
    program_.set(directionalRGB_, sun.color * (sun.enabled && ibl.direct ? sun.intensity : 0.f));
    for (std::size_t i = 0; i < points_.size(); ++i) {
        const auto& p = lights.points[i];
        program_.set(points_[i].positionNear, glm::vec4(p.position, p.minDistance * p.minDistance));
        program_.set(points_[i].rgb, p.color * (p.enabled && ibl.direct ? p.intensity : 0.f));
    }
}

void MaterialProgram::transform(const glm::mat4& model, const glm::mat3& normal) const {
    program_.set(model_, model);
    program_.set(normal_, normal);
}

void MaterialProgram::factors(glm::vec4 base, glm::vec4 surface, glm::vec3 emissive, int textures) const {
    program_.set(present_, textures);
    program_.set(baseColorFactor_, base);
    program_.set(surface_, surface);
    program_.set(emissiveFactor_, emissive);
}

AssetGpu::AssetGpu(const std::filesystem::path& shaderDir, const AssetData& asset)
    : program_(shaderDir) {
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
        instances_.push_back({node.world, glm::mat3(glm::transpose(glm::inverse(glm::dmat3(node.world)))), *node.mesh});
    }
}

void AssetGpu::draw(const glm::mat4& view, const glm::mat4& projection,
                    MaterialView mode, bool normalMapEnabled, const Lighting& lights, glm::vec3 eye,
                    const IblSettings& ibl, const ShadowSettings& shadow) const {
    program_.begin(view, projection, mode, normalMapEnabled, lights, eye, ibl, shadow);
    for (const auto& instance : instances_) {
        program_.transform(instance.model, instance.normal);
        for (const auto& primitive : meshes_[instance.mesh]) {
            const auto& material = materials_[primitive.material];
            program_.factors(material.baseColor, material.surface, material.emissive, material.present);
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

void AssetGpu::drawDepth(const ShadowMap& shadow) const {
    for (const auto& instance : instances_)
        for (const auto& primitive : meshes_[instance.mesh])
            shadow.draw(primitive.geometry, instance.model);
}

} // namespace renderlab
