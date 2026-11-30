#include "asset_smoke.hpp"
#include "asset_gpu.hpp"
#include "ownership_smoke.hpp"

#include <glm/ext/matrix_transform.hpp>
#include <glm/geometric.hpp>

#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace renderlab {
namespace {

using Rgb = std::array<int, 3>;
constexpr glm::mat4 identity(1.0f);
struct Frame {
    int width, height;
    int checks{};

    void require(bool passed, const char* label) {
        if (!passed) throw std::runtime_error(std::string("Asset smoke failed: ") + label);
        ++checks;
    }

    Rgb read(float x, float y) const {
        std::array<GLubyte, 4> c{};
        glReadPixels(static_cast<int>((x + 1) * 0.5f * width), static_cast<int>((y + 1) * 0.5f * height),
                     1, 1, GL_RGBA, GL_UNSIGNED_BYTE, c.data());
        return {c[0], c[1], c[2]};
    }

    void pixel(const char* label, float x, float y, Rgb expected) {
        const auto c = read(x, y);
        std::cout << label << " ndc=(" << x << ',' << y << ") rgb=(" << c[0] << ',' << c[1] << ',' << c[2]
                  << ") expected=(" << expected[0] << ',' << expected[1] << ',' << expected[2] << ") +/-3\n";
        require(std::abs(c[0]-expected[0]) <= 3 && std::abs(c[1]-expected[1]) <= 3 &&
                std::abs(c[2]-expected[2]) <= 3, label);
    }
};

void draw(const AssetGpu& gpu, MaterialView mode, bool normal = true) {
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    gpu.draw(identity, identity, mode, normal);
}

void importedPixels(Frame& f, const AssetGpu& gpu) {
    using V = MaterialView;
    draw(gpu, V::LinearBaseColor);
    f.pixel("base-linear", -.7f,.25f, {55,7,34});
    draw(gpu, V::BaseColor);
    f.pixel("base upper left", -.7f,.25f, {128,44,102});
    f.pixel("base upper right", -.3f,.25f, {224,20,48});
    f.pixel("base lower left", -.7f,-.25f, {32,116,30});
    f.pixel("base lower right", -.3f,-.25f, {64,68,120});
    f.pixel("second primitive base factor", .3f,.25f, {137,188,225});
    f.pixel("transformed miniature instance", .1f,.8f, {137,188,225});
    f.pixel("translated top edge", -.7f,.475f, {128,44,102});
    f.pixel("between primitives", 0,0, {9,12,19});
    f.pixel("outside silhouette", .98f,.95f, {9,12,19});
    draw(gpu, V::BaseAlpha);
    f.pixel("base alpha linear times factor", -.7f,.25f, {64,64,64});
    draw(gpu, V::Metallic);
    f.pixel("metallic B times factor", -.7f,.25f, {96,96,96});
    f.pixel("missing metallic texture", .3f,.25f, {255,255,255});
    draw(gpu, V::Roughness);
    f.pixel("roughness G times factor", -.7f,.25f, {16,16,16});
    f.pixel("missing roughness texture", .3f,.25f, {255,255,255});
    draw(gpu, V::Occlusion);
    f.pixel("occlusion R strength one half", -.7f,.25f, {192,192,192});
    f.pixel("missing AO", .3f,.25f, {255,255,255});
    draw(gpu, V::Emissive);
    f.pixel("emissive sRGB preview", -.7f,.25f, {92,64,102});
    f.pixel("missing emissive", .3f,.25f, {0,0,0});
    draw(gpu, V::UV0);
    f.pixel("source UV", -.7f,.25f, {64,64,0});
    draw(gpu, V::GeometricNormal);
    f.pixel("geometric +Z", -.7f,.25f, {128,128,255});
    draw(gpu, V::MappedNormal);
    f.pixel("negative handedness and half scale", -.7f,.25f, {128,83,247});
    f.pixel("flat map", -.3f,.25f, {128,128,255});
    f.pixel("positive handedness and unit scale", .3f,.25f, {128,204,230});
    draw(gpu, V::MappedNormal, false);
    f.pixel("normal map disabled", -.7f,.25f, {128,128,255});
}

// Temporarily change only the driver's level-0 internal format. Both negative controls
// still run the project's ordinary upload, material binding, shader and readback.
PFNGLTEXIMAGE2DPROC driverTexImage{};
void GLAD_API_PTR invertedFormat(GLenum target, GLint level, GLint format, GLsizei width, GLsizei height,
                                 GLint border, GLenum layout, GLenum type, const void* pixels) {
    if (format == GL_RGBA8) format = GL_SRGB8_ALPHA8;
    else if (format == GL_SRGB8_ALPHA8) format = GL_RGBA8;
    driverTexImage(target, level, format, width, height, border, layout, type, pixels);
}
struct InvertStorage {
    InvertStorage() { driverTexImage = glad_glTexImage2D; glad_glTexImage2D = invertedFormat; }
    ~InvertStorage() { glad_glTexImage2D = driverTexImage; }
};

void storageControls(Frame& f, const std::filesystem::path& shaderDir, AssetData& data) {
    for (auto& material : data.materials) material.occlusionStrength = 1;
    const AssetGpu correct(shaderDir, data);
    draw(correct, MaterialView::Occlusion);
    f.pixel("linear texture 128", -.7f,.25f, {128,128,128});
    const AssetGpu wrong = [&] {
        InvertStorage invert;
        return AssetGpu(shaderDir, data);
    }();
    draw(wrong, MaterialView::LinearBaseColor);
    f.require(std::abs(f.read(-.7f,.25f)[0] - 55) > 3, "linear color storage escaped sRGB assertion");
    f.pixel("wrong storage color as linear", -.7f,.25f, {128,32,48});
    draw(wrong, MaterialView::Occlusion);
    f.require(std::abs(f.read(-.7f,.25f)[0] - 128) > 3, "sRGB data storage escaped linear assertion");
    f.pixel("wrong storage data as sRGB", -.7f,.25f, {55,55,55});
}

void nonuniformBasis(Frame& f, const std::filesystem::path& shaderDir) {
    auto data = importAsset(shaderDir.parent_path() / "models/diagnostic/varying.gltf");
    const auto& node = data.nodes.front();
    const AssetGpu gpu(shaderDir, data);
    // Center weights are (1/4,1/4,1/2). Half the vertices' influence is
    // (sqrt(3)/2,0,1/2), the other half +Z. Inverse X scale = 1/2.
    draw(gpu, MaterialView::GeometricNormal);
    f.pixel("nonuniform varying geometric normal", 0,0, {163,128,250});
    const auto axis = [&](MaterialView v) {
        draw(gpu, v);
        const auto rgb = f.read(0,0);
        return glm::vec3(rgb[0],rgb[1],rgb[2]) / 127.5f - 1.f;
    };
    const auto n = axis(MaterialView::GeometricNormal);
    const auto t = axis(MaterialView::Tangent);
    const auto b = axis(MaterialView::Bitangent);
    for (auto a : {n,t,b}) f.require(std::abs(glm::length(a)-1) < .015f, "unit TBN axes");
    for (float d : {glm::dot(n,t),glm::dot(n,b),glm::dot(t,b)}) f.require(std::abs(d)<.015f,"orthogonal TBN axes");
    f.require(glm::dot(glm::cross(n,t),b) < -.98f, "orientation of nonuniform TBN");
    draw(gpu, MaterialView::MappedNormal);
    f.pixel("orthogonal TBN mapped normal", 0,0, {220,51,172});
    for (auto& vertex : data.meshes.front().primitives.front().geometry.vertices) vertex.tangent.w = 0;
    const AssetGpu degenerate(shaderDir, data);
    draw(degenerate, MaterialView::MappedNormal);
    f.pixel("degenerate UV face with normal map", 0,0, {163,128,250});
    data.materials.at(data.meshes.front().primitives.front().material)
        .textures.at(static_cast<std::size_t>(TextureSlot::Normal)).reset();
    const AssetGpu missing(shaderDir, data);
    draw(missing, MaterialView::MappedNormal);
    f.pixel("missing normal map", 0,0, {163,128,250});
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    GeometryProgram legacy(shaderDir);
    legacy.draw(Mesh(data.meshes.front().primitives.front().geometry), node.world, glm::mat3(glm::scale(identity,glm::vec3(.5f,2,1))),
                identity, identity, glm::vec3(1), DebugView::WorldNormal);
    f.pixel("M1 nonuniform varying geometric normal", 0,0, {163,128,250});
}

void normalScaleLimits(Frame& f, const std::filesystem::path& shaderDir, AssetData& data) {
    auto& primitive = data.meshes.front().primitives.front();
    auto& mat = data.materials.at(primitive.material);
    // Both extreme scales overflow the squared length of a naively scaled normal.
    mat.normalScale = 1e30f;
    draw(AssetGpu(shaderDir, data), MaterialView::MappedNormal);
    f.pixel("normalScale +1e30 finite tangent-plane limit", -.7f,.25f, {128,0,128});
    mat.normalScale = -1e30f;
    draw(AssetGpu(shaderDir, data), MaterialView::MappedNormal);
    f.pixel("normalScale -1e30 finite tangent-plane limit", -.7f,.25f, {127,255,128});

    // Sample exactly between a black and a white texel via the real linear sampler.
    // RGB=.5 decodes to a zero tangent-space direction; the geometric normal is +Z.
    auto& binding = mat.textures.at(static_cast<std::size_t>(TextureSlot::Normal)).value();
    auto& image = data.images.at(binding.image);
    image.width = 2;
    image.height = 1;
    image.rgba = {0,0,0,255, 255,255,255,255};
    binding.sampler.minFilter = binding.sampler.magFilter = GL_LINEAR;
    for (auto& vertex : primitive.geometry.vertices) vertex.uv = {.5f,.5f};
    mat.normalScale = 1;
    draw(AssetGpu(shaderDir, data), MaterialView::MappedNormal);
    f.pixel("filtered zero normal falls back to geometry", -.7f,.25f, {128,128,255});
}

} // namespace

void verifyAssetPixels(const std::filesystem::path& assets, int width, int height, int displayedChecks) {
    Frame frame{width,height,displayedChecks};
    GLint drawFB{}, readFB{};
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &drawFB);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &readFB);
    frame.require(drawFB == 0 && readFB == 0 && !glIsEnabled(GL_FRAMEBUFFER_SRGB), "default linear framebuffer");
    glReadBuffer(GL_BACK);
    // Inspect the actual selected asset under its fitted interactive camera first.
    int foreground{};
    std::vector<float> depth(static_cast<std::size_t>(width));
    for (int row = 1; row < 24; ++row) {
        glReadPixels(0, height * row / 24, width, 1, GL_DEPTH_COMPONENT, GL_FLOAT, depth.data());
        for (int col = 1; col < 40; ++col)
            if (depth[width * col / 40] < 1.f) ++foreground;
    }
    std::cout << "interactive scene occupied depth samples=" << foreground << "/897\n";
    frame.require(foreground > 0, "selected asset visible under fitted camera");

    const auto shaders = assets / "shaders";
    auto data = importAsset(assets / "models/diagnostic/diagnostic.gltf");
    const AssetGpu gpu(shaders, data);
    importedPixels(frame, gpu);
    storageControls(frame, shaders, data);
    nonuniformBasis(frame, shaders);
    normalScaleLimits(frame, shaders, data);
    const auto ownershipChecks = verifyOwnership(shaders);
    std::cout << "M2 material/scene assertions=" << frame.checks
              << " ownership assertions=" << ownershipChecks << '\n';
}
} // namespace renderlab
