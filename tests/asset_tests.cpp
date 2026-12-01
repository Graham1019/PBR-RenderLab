#include "asset.hpp"

#include <glm/geometric.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {
using namespace renderlab;
namespace fs = std::filesystem;

void check(bool value, const char* label) {
    if (!value) throw std::runtime_error(label);
}

void near(float value, float expected, const char* label) {
    check(std::abs(value - expected) < 0.00002f, label);
}

void near(glm::vec3 value, glm::vec3 expected, const char* label) {
    check(glm::length(value - expected) < 0.00002f, label);
}

const ImageData& imageFor(const AssetData& data, const MaterialData& mat, TextureSlot slot) {
    return data.images.at(mat.texture(slot).value().image);
}

void checkDiagnostic(const AssetData& data) {
    using Slot = TextureSlot;
    check(data.meshes.size() == 1 && data.nodes.size() == 3, "Two panel instances share a single mesh");
    check(data.materials.size() == 2 && data.images.size() == 2, "Material and image ownership");
    const auto& root = data.nodes.at(0);
    const auto& main = data.nodes.at(1);
    const auto& miniature = data.nodes.at(2);
    check(!root.mesh && !root.parent && main.parent == 0 && miniature.parent == 0, "Tree topology");
    check(main.mesh == 0 && miniature.mesh == main.mesh, "Shared node mesh reference");
    near(root.world[3], {.125f, .2f, 0}, "Root TRS translation");
    near(main.local[3], {-.125f, -.1f, 0}, "Local child TRS");
    near(main.world[3], {0, .1f, 0}, "Composed child transform");
    near(data.worldLow, {-.9f, -.5f, 0}, "Selected scene lower world bound");
    near(data.worldHigh, {.9f, .88f, 0}, "Selected scene upper world bound includes the raised instance");
    near(miniature.world * glm::vec4(1, 2, 3, 1), {.2f, 1.2f, .6f}, "Parent times child matrix");

    const auto& primitives = data.meshes.front().primitives;
    check(primitives.size() == 2 && primitives[0].material != primitives[1].material, "Primitive materials");
    constexpr std::array<std::uint32_t, 6> quad{0, 1, 2, 0, 2, 3};
    for (const auto& p : primitives) {
        check(p.geometry.vertices.size() == 4, "Preserve vertices with supplied tangents");
        check(std::ranges::equal(p.geometry.indices, quad), "8-bit and 16-bit indices preserve order");
    }
    const auto& left = primitives[0].geometry.vertices;
    const auto& right = primitives[1].geometry.vertices;
    near(left.at(0).position, {-.9f, -.6f, 0}, "Accessor and view offsets");
    near(right.at(2).position, {.9f, .4f, 0}, "Interleaved stride");
    check(left[0].uv == glm::vec2(0, 1) && right[2].uv == glm::vec2(1), "Normalized UV orientation");
    check(left[0].tangent == glm::vec4(1, 0, 0, -1) && right[0].tangent == glm::vec4(1, 0, 0, 1),
          "Authored tangent sign and direction");
    const auto& mat = data.materials.at(primitives[0].material);
    check(mat.name == "Data and color", "Owned material name");
    check(mat.baseColorFactor == glm::vec4(1, .5f, .25f, .5f) &&
          mat.emissiveFactor == glm::vec3(.5f, 1, .25f), "Color factors");
    check(mat.normalScale == .5f && mat.occlusionStrength == .5f &&
          mat.metallicFactor == .5f && mat.roughnessFactor == .25f, "Data factors");
    const auto& color = imageFor(data, mat, Slot::BaseColor);
    const std::array<unsigned char, 16> rgba{128, 64, 192, 128, 224, 32, 96, 160,
                                             32, 160, 64, 192, 64, 96, 224, 224};
    check(color.width == 2 && color.height == 2 && std::ranges::equal(color.rgba, rgba),
          "All PNG bytes in file-row order including alpha");
    check(mat.texture(Slot::BaseColor)->image == mat.texture(Slot::MetallicRoughness)->image &&
          mat.texture(Slot::Occlusion)->image == mat.texture(Slot::Emissive)->image &&
          mat.texture(Slot::Occlusion)->image == mat.texture(Slot::BaseColor)->image,
          "Four slots share the CPU image");
    check(colorSpace(Slot::BaseColor) == ColorSpace::SRGB && colorSpace(Slot::Emissive) == ColorSpace::SRGB &&
          colorSpace(Slot::Occlusion) == ColorSpace::Linear && colorSpace(Slot::Normal) == ColorSpace::Linear &&
          colorSpace(Slot::MetallicRoughness) == ColorSpace::Linear, "Slot transfer functions");
    const auto& sampler = mat.texture(Slot::BaseColor)->sampler;
    check(sampler.minFilter == 9728 && sampler.magFilter == 9728 &&
          sampler.wrapS == 33071 && sampler.wrapT == 33071, "Nearest clamp sampler");
    // Independent expectations in linear space for the upper-left texel.
    near(color.rgba[2] / 255.f * mat.metallicFactor, .37647059f, "B times metallic factor");
    near(color.rgba[1] / 255.f * mat.roughnessFactor, .06274510f, "G times perceptual roughness factor");
    near(1.f + mat.occlusionStrength * (color.rgba[0] / 255.f - 1.f), .75098039f, "R mixed by AO strength");
    const auto& normal = imageFor(data, mat, Slot::Normal);
    const glm::vec3 decoded = 2.f * glm::vec3(normal.rgba.at(0), normal.rgba.at(1), normal.rgba.at(2)) / 255.f - 1.f;
    const glm::vec3 n = left[0].normal, t(left[0].tangent);
    const glm::vec3 b = glm::cross(n, t) * left[0].tangent.w;
    const auto mapped = glm::normalize(mat.normalScale * (decoded.x * t + decoded.y * b) + decoded.z * n);
    near(mapped, {.00228510f, -.34961955f, .93688898f}, "Normal scale and negative handedness");
    const auto& fallback = data.materials.at(primitives[1].material);
    check(fallback.metallicFactor == 1 && fallback.roughnessFactor == 1 && fallback.normalScale == 1 &&
          fallback.occlusionStrength == 1 && fallback.emissiveFactor == glm::vec3(0), "glTF factor defaults");
    check(!fallback.texture(Slot::BaseColor) && !fallback.texture(Slot::MetallicRoughness) &&
          !fallback.texture(Slot::Occlusion) && !fallback.texture(Slot::Emissive), "Missing texture slots");
}

void checkSeam(const AssetData& data) {
    const auto& mesh = data.meshes.at(0);
    const auto& p = mesh.primitives.at(0);
    const auto& geometry = p.geometry;
    check(geometry.indices.size() == 6 && geometry.vertices.size() == 6, "Mirrored UV seam splits both corners");
    constexpr std::array<std::array<float, 2>, 6> positions{{
        {-1,-1}, {1,-1}, {1,1}, {-1,-1}, {1,1}, {-1,1}}};
    for (std::size_t i = 0; i < 6; ++i) {
        const auto& v = geometry.vertices.at(geometry.indices[i]);
        near(v.position, {positions[i][0], positions[i][1], 0}, "32-bit indices preserve corner ordering");
        near(glm::dot(v.normal, glm::vec3(v.tangent)), 0, "Mikk T perpendicular to N");
        near(glm::length(glm::vec3(v.tangent)), 1, "Mikk unit tangent");
        near(v.tangent.w, i < 3 ? 1.f : -1.f, "Mikk corner handedness");
    }
    check(geometry.indices[0] != geometry.indices[3] && geometry.indices[2] != geometry.indices[4],
          "Incompatible corners have distinct indices");
    const auto& second = mesh.primitives.at(1);
    const std::array<std::uint32_t, 3> sequential{0, 1, 2};
    check(std::ranges::equal(second.geometry.indices, sequential), "Sequential indices on non-indexed input");
    const auto& defaults = data.materials.at(second.material);
    check(defaults.baseColorFactor == glm::vec4(1) && defaults.metallicFactor == 1 &&
          defaults.roughnessFactor == 1 && defaults.emissiveFactor == glm::vec3(0) &&
          defaults.normalScale == 1 && defaults.occlusionStrength == 1, "Implicit default material");
    check(std::none_of(defaults.textures.begin(), defaults.textures.end(), [](const auto& t) { return t.has_value(); }),
          "Implicit default material has no texture/UV requirements");
    const auto& jpeg = imageFor(data, data.materials.at(p.material), TextureSlot::Emissive);
    check(jpeg.width == 8 && jpeg.height == 8 && jpeg.rgba.size() == 256, "JPEG decoded to RGBA");
    check(jpeg.rgba.front() == 128 && jpeg.rgba.at(3) == 255, "Gray JPEG center value and opaque alpha");
    near(data.nodes.at(0).world * glm::vec4(2, 3, 1, 1), {-2, -3, 1}, "glTF xyzw quaternion");
}

void checkRealModel(const fs::path& models) {
    const auto data = importAsset(models / "WaterBottle/WaterBottle.glb");
    check(data.nodes.size() == 1 && data.meshes.size() == 1 && data.materials.size() == 1 &&
          data.images.size() == 4, "WaterBottle resource counts");
    const auto& p = data.meshes.front().primitives.at(0);
    check(p.geometry.vertices.size() == 2549 + 82 && p.geometry.indices.size() == 13530,
          "WaterBottle source geometry plus isolated UV-degenerate vertices");
    std::size_t fallbackFaces = 0;
    for (std::size_t i = 0; i < p.geometry.indices.size(); i += 3) {
        auto vertex = [&](std::size_t corner) -> const Vertex& {
            return p.geometry.vertices.at(p.geometry.indices.at(i + corner));
        };
        const auto ab = vertex(1).uv - vertex(0).uv, ac = vertex(2).uv - vertex(0).uv;
        const bool degenerate = std::abs(ab.x * ac.y - ab.y * ac.x) < 1e-12f;
        for (std::size_t corner = 0; corner < 3; ++corner)
            check((vertex(corner).tangent.w == 0) == degenerate, "Fallback applies only to UV-degenerate faces");
        if (degenerate) ++fallbackFaces;
    }
    check(fallbackFaces == 80 && p.geometricNormalFaces == 80, "WaterBottle geometric-normal fallback count");
    const auto& mat = data.materials.at(p.material);
    for (const auto& slot : mat.textures) check(slot.has_value(), "WaterBottle has all five slots");
    check(mat.texture(TextureSlot::Occlusion)->image == mat.texture(TextureSlot::MetallicRoughness)->image,
          "WaterBottle shares ORM image");
    for (const auto& img : data.images)
        check(img.width == 2048 && img.height == 2048 && img.rgba.size() == 2048 * 2048 * 4, "WaterBottle image dimensions");
}

int run(int argc, fs::path option, fs::path probe) {
    try {
        if (argc == 3 && option == "--probe") {
            try { importAsset(probe); }
            catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 2; }
            return 0;
        }
        if (argc != 2) throw std::runtime_error("Expected models directory, or --probe MODEL");
        const fs::path dir = option / "diagnostic";
        // Import another asset before inspecting either. Both must own all parser-derived data.
        const auto external = importAsset(dir / "diagnostic.gltf");
        const auto binary = importAsset(dir / "diagnostic.glb");
        checkDiagnostic(external);
        checkDiagnostic(binary);
        checkSeam(importAsset(dir / "seam.gltf"));
        checkSeam(importAsset(dir / "seam.glb"));
        const auto varying = importAsset(dir / "varying.gltf");
        near(varying.nodes.at(0).world * glm::vec4(.4f, -1.6f, 0, 1), {.8f, -.8f, 0}, "Nonuniform TRS");
        near(varying.meshes.at(0).primitives.at(0).geometry.vertices.at(2).uv.x, 32768.f / 65535.f,
             "Normalized intermediate UV");
        checkRealModel(option);
        std::cout << "PASS external/GLB scenes, image ownership, sampler/material semantics, seam tangents and WaterBottle\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
} // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
    return run(argc, argc > 1 ? argv[1] : L"", argc > 2 ? argv[2] : L"");
}
#else
int main(int argc, char** argv) {
    return run(argc, argc > 1 ? argv[1] : "", argc > 2 ? argv[2] : "");
}
#endif
