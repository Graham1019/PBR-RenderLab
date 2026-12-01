#include "memory_smoke.hpp"

#include "asset_scene.hpp"
#include "hdr.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace renderlab {
namespace {

// Only the explicit memory check traces driver names; regular uploads never query their storage.
class UploadTrace {
public:
    UploadTrace() {
        active = this;
        glGenTextures = recordTextures;
        glGenBuffers = recordBuffers;
    }
    ~UploadTrace() {
        glGenTextures = originalTextures;
        glGenBuffers = originalBuffers;
        active = nullptr;
    }
    UploadTrace(const UploadTrace&) = delete;
    UploadTrace& operator=(const UploadTrace&) = delete;
    std::vector<GLuint> textures, buffers;

    std::uint64_t textureBytes() const {
        GLint previous{};
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous);
        std::uint64_t bytes{};
        for (const auto texture : textures) {
            glBindTexture(GL_TEXTURE_2D, texture);
            for (int level = 0; ; ++level) {
                GLint w{}, h{}, channelBits{};
                glGetTexLevelParameteriv(GL_TEXTURE_2D, level, GL_TEXTURE_WIDTH, &w);
                glGetTexLevelParameteriv(GL_TEXTURE_2D, level, GL_TEXTURE_HEIGHT, &h);
                if (w == 0 || h == 0) break;
                int sum{};
                for (GLenum key : {GL_TEXTURE_RED_SIZE, GL_TEXTURE_GREEN_SIZE, GL_TEXTURE_BLUE_SIZE, GL_TEXTURE_ALPHA_SIZE}) {
                    glGetTexLevelParameteriv(GL_TEXTURE_2D, level, key, &channelBits);
                    sum += channelBits;
                }
                bytes += std::uint64_t(w) * h * sum / 8;
                if (w == 1 && h == 1) break;
            }
        }
        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(previous));
        return bytes;
    }
    std::uint64_t bufferBytes() const {
        GLint previous{};
        glGetIntegerv(GL_COPY_READ_BUFFER, &previous);
        std::uint64_t sum{};
        for (const auto buffer : buffers) {
            glBindBuffer(GL_COPY_READ_BUFFER, buffer);
            GLint64 bytes{};
            glGetBufferParameteri64v(GL_COPY_READ_BUFFER, GL_BUFFER_SIZE, &bytes);
            sum += static_cast<std::uint64_t>(bytes);
        }
        glBindBuffer(GL_COPY_READ_BUFFER, static_cast<GLuint>(previous));
        return sum;
    }

private:
    static inline UploadTrace* active{};
    PFNGLGENTEXTURESPROC originalTextures = glGenTextures;
    PFNGLGENBUFFERSPROC originalBuffers = glGenBuffers;
    static void GLAD_API_PTR recordTextures(GLsizei n, GLuint* names) {
        active->originalTextures(n, names);
        active->textures.insert(active->textures.end(), names, names + n);
    }
    static void GLAD_API_PTR recordBuffers(GLsizei n, GLuint* names) {
        active->originalBuffers(n, names);
        active->buffers.insert(active->buffers.end(), names, names + n);
    }
};

struct Sample {
    glm::vec4 color;
    float depth;
};

std::vector<Sample> image(const AssetScene& scene, const HdrTarget& target) {
    target.begin();
    scene.draw(target.width(), target.height());
    target.bindRead();
    const auto pixels = static_cast<std::size_t>(target.width()) * target.height();
    std::vector<glm::vec4> color(pixels);
    std::vector<float> depth(pixels);
    glReadPixels(0, 0, target.width(), target.height(), GL_RGBA, GL_FLOAT, color.data());
    glReadPixels(0, 0, target.width(), target.height(), GL_DEPTH_COMPONENT, GL_FLOAT, depth.data());
    std::vector<Sample> result;
    for (int y = 6; y < target.height(); y += 12) {
        for (int x = 6; x < target.width(); x += 12) {
            const auto index = static_cast<std::size_t>(y) * target.width() + x;
            const auto& s = result.emplace_back(Sample{color[index], depth[index]});
            if (!std::isfinite(s.depth) || !std::isfinite(s.color.r) || !std::isfinite(s.color.g) ||
                !std::isfinite(s.color.b)) throw std::runtime_error("Nonfinite model switch readback");
        }
    }
    return result;
}

int differences(const std::vector<Sample>& a, const std::vector<Sample>& b) {
    int count{};
    for (std::size_t i = 0; i < a.size(); ++i) {
        const auto rgb = glm::abs(a[i].color - b[i].color);
        if (std::max({rgb.r, rgb.g, rgb.b}) > .002f || std::abs(a[i].depth - b[i].depth) > 1.e-5f) ++count;
    }
    return count;
}
} // namespace

void verifyAssetMemorySwitch(const std::filesystem::path& assets) {
    int assertions{};
    auto check = [&](bool condition, const char* label) {
        if (!condition) throw std::runtime_error(std::string("M6 memory assertion failed: ") + label);
        ++assertions;
    };
    const auto bottle = assets / "models/WaterBottle/WaterBottle.glb";
    const auto diagnostic = assets / "models/diagnostic/diagnostic.gltf";
    HdrTarget target;
    target.resize(192, 192, GL_RGBA32F);
    std::optional<AssetScene> scene;
    {
        UploadTrace trace;
        scene.emplace(assets, bottle, "lit", 1.f);
        const auto bytes = scene->storage();
        check(trace.textureBytes() == bytes.textureBytes, "texture levels match preflight");
        check(trace.bufferBytes() == bytes.vertexBytes + bytes.indexBytes, "buffer sizes match preflight");
        check(trace.textures.size() == 4, "WaterBottle MR/AO share storage");
        std::cout << "M6 GL model storage texture bytes=" << bytes.textureBytes
                  << " buffer bytes=" << bytes.vertexBytes + bytes.indexBytes << '\n';
    }
    const auto oldBytes = scene->storage().total();
    const auto candidate = planAssetUpload(importAsset(diagnostic)).storage.total();
    const auto overlap = oldBytes + candidate;
    const auto baseline = image(*scene, target);
    check(std::count_if(baseline.begin(), baseline.end(), [](const Sample& s) {
        return s.depth < 1.f && s.color.r + s.color.g + s.color.b > .005f;
    }) > 4, "visible WaterBottle lighting");

    scene->camera.orbit(13.f, -5.f);
    scene->lights.directional.intensity = .8f;
    const auto edited = image(*scene, target);
    check(differences(edited, baseline) > 4, "edited camera and light visible");
    {
        UploadTrace trace;
        bool rejected = false;
        try { scene->load(diagnostic, 1.f, overlap - 1); }
        catch (const std::runtime_error& e) {
            rejected = std::string_view(e.what()).starts_with("Asset switch GPU budget exceeded");
        }
        check(rejected, "one byte over switch budget rejected");
        check(trace.textures.empty() && trace.buffers.empty(), "budget preflight precedes uploads");
    }
    check(differences(edited, image(*scene, target)) == 0, "budget failure preserves old HDR and depth");
    {
        UploadTrace trace;
        bool rejected = false;
        try { scene->load(diagnostic, 0.f, overlap); }
        catch (const std::invalid_argument& e) {
            rejected = std::string_view(e.what()).find("aspect") != std::string_view::npos;
        }
        check(rejected && !trace.textures.empty() && !trace.buffers.empty(), "post-upload framing failure");
        check(std::none_of(trace.textures.begin(), trace.textures.end(), [](GLuint id) { return glIsTexture(id); }) &&
              std::none_of(trace.buffers.begin(), trace.buffers.end(), [](GLuint id) { return glIsBuffer(id); }),
              "failed candidate textures and buffers destroyed");
    }
    check(differences(edited, image(*scene, target)) == 0, "post-upload failure preserves old HDR and depth");
    scene->load(diagnostic, 1.f, overlap);
    check(scene->storage().total() == candidate && differences(baseline, image(*scene, target)) > 4,
          "exact budget accepts candidate and changes image");
    scene->load(bottle, 1.f, overlap);
    check(differences(baseline, image(*scene, target)) == 0, "switch back restores WaterBottle pixels");
    check(scene->metadata().releasedPayload >= 4ull * 2048 * 2048 * 4, "decoded WaterBottle payload released");
    check(glGetError() == GL_NO_ERROR, "GL state after model switching");
    std::cout << "M6 memory switch old=" << oldBytes << " candidate=" << candidate
              << " overlap=" << overlap << " bytes; samples=" << baseline.size() << '\n';
    std::cout << "M6 memory assertions=" << assertions << " PASS\n";
}
} // namespace renderlab
