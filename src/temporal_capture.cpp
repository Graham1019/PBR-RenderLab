#include "temporal_capture.hpp"

#include "hdr.hpp"
#include "source_version.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace renderlab {
namespace {

struct TextureReadbackState {
    static constexpr std::array<GLenum, 5> packFields{
        GL_PACK_ALIGNMENT, GL_PACK_ROW_LENGTH, GL_PACK_SKIP_PIXELS, GL_PACK_SKIP_ROWS, GL_PACK_SWAP_BYTES
    };
    std::array<GLint, packFields.size()> saved{};
    GLint texture{}, packBuffer{};

    TextureReadbackState() {
        // Use the active unit, leaving the active texture selector and both FBOs untouched.
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
        glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &packBuffer);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        for (std::size_t i = 0; i < packFields.size(); ++i) {
            glGetIntegerv(packFields[i], &saved[i]);
            glPixelStorei(packFields[i], packFields[i] == GL_PACK_ALIGNMENT ? 1 : 0);
        }
    }
    ~TextureReadbackState() {
        for (std::size_t i = 0; i < packFields.size(); ++i) glPixelStorei(packFields[i], saved[i]);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, packBuffer);
        glBindTexture(GL_TEXTURE_2D, texture);
    }
};

void readTexture(GLuint texture, GLenum channels, GLenum type, void* destination) {
    glBindTexture(GL_TEXTURE_2D, texture);
    glGetTexImage(GL_TEXTURE_2D, 0, channels, type, destination);
    if (GLenum error = glGetError(); error != GL_NO_ERROR) {
        std::ostringstream message;
        message << "Temporal diagnostic texture readback failed, GL error 0x" << std::hex << error;
        throw std::runtime_error(message.str());
    }
}

std::ofstream output(const std::filesystem::path& path, std::ios_base::openmode mode = std::ios::out) {
    std::ofstream stream(path, std::ios::binary | mode);
    stream.exceptions(std::ios::badbit | std::ios::failbit);
    stream.imbue(std::locale::classic());
    return stream;
}

void writePfm(const std::filesystem::path& path, int w, int h, bool rgb, const std::vector<float>& pixels) {
    static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
    auto file = output(path);
    file << (rgb ? "PF\n" : "Pf\n") << w << ' ' << h << "\n-1.0\n";
    if constexpr (std::endian::native == std::endian::little) {
        file.write(reinterpret_cast<const char*>(pixels.data()), static_cast<std::streamsize>(pixels.size() * sizeof(float)));
    } else {
        for (float v : pixels) {
            auto bytes = std::bit_cast<std::array<char, 4>>(v);
            std::reverse(bytes.begin(), bytes.end());
            file.write(bytes.data(), bytes.size());
        }
    }
    file.close();
}

void writePgm(const std::filesystem::path& path, int w, int h, const std::vector<GLubyte>& pixels) {
    auto file = output(path);
    file << "P5\n" << w << ' ' << h << "\n255\n";
    for (int y = h - 1; y >= 0; --y)
        file.write(reinterpret_cast<const char*>(pixels.data() + static_cast<std::size_t>(y) * w), w);
    file.close();
}

// Metadata labels are generated within the renderer. Escape quotes and slashes
// and reject control characters before opening the manifest.
std::string quote(std::string_view label) {
    for (unsigned char ch : label)
        if (ch < 32) throw std::invalid_argument("Control character in temporal capture label");
    std::ostringstream escaped;
    escaped << std::quoted(std::string(label));
    return escaped.str();
}

} // namespace

void captureTemporalFrame(const std::filesystem::path& dir, int index, const HdrTarget& target,
                          bool resolved, double sceneTime, int phase, unsigned historyAge,
                          glm::vec2 jitterUV, const char* aaMode, bool clip, const char* resetReason) {
    const int w = target.width(), h = target.height();
    if (index < 0 || w <= 0 || h <= 0 || !target.linearDepth() || (resolved && !target.hasHistory()) ||
        !std::isfinite(sceneTime) || !std::isfinite(jitterUV.x) || !std::isfinite(jitterUV.y) || !aaMode || !resetReason)
        throw std::invalid_argument("Invalid temporal sequence metadata or missing scene attachments");

    std::ostringstream stem;
    stem << "frame-" << std::setw(6) << std::setfill('0') << index;
    const auto colorName = stem.str() + "-color.pfm";
    const auto depthName = stem.str() + "-depth.pfm";
    const auto reasonName = stem.str() + "-reason.pgm";
    if (std::filesystem::exists(dir / colorName) || std::filesystem::exists(dir / depthName) ||
        (resolved && std::filesystem::exists(dir / reasonName)))
        throw std::runtime_error("Temporal capture frame already exists");

    const auto total = static_cast<std::size_t>(w) * h;
    std::vector<float> rgb(total * 3), depth(total);
    std::vector<GLubyte> reasons(resolved ? total : 0);
    {
        TextureReadbackState pack;
        readTexture(resolved ? target.resolvedColor() : target.color(), GL_RGB, GL_FLOAT, rgb.data());
        readTexture(target.linearDepth(), GL_RED, GL_FLOAT, depth.data());
        if (resolved) readTexture(target.reasonTexture(), GL_RED, GL_UNSIGNED_BYTE, reasons.data());
    }
    if (std::any_of(rgb.begin(), rgb.end(), [](float v) { return !std::isfinite(v); }) ||
        std::any_of(depth.begin(), depth.end(), [](float v) { return !std::isfinite(v) || v < 0.f; }))
        throw std::runtime_error("Nonfinite color or invalid raw depth in temporal frame " + std::to_string(index));

    std::array<std::size_t, 256> counts{};
    for (auto reason : reasons) ++counts[reason];

    std::ostringstream record;
    record.imbue(std::locale::classic());
    record << std::setprecision(std::numeric_limits<double>::max_digits10)
           << "{\"index\":" << index << ",\"width\":" << w << ",\"height\":" << h
           << ",\"scene_time\":" << sceneTime << ",\"phase\":" << phase << ",\"history_age\":" << historyAge
           << ",\"jitter_uv\":[" << jitterUV.x << ',' << jitterUV.y << "],\"aa_mode\":" << quote(aaMode)
           << ",\"clip\":" << std::boolalpha << clip << ",\"resolved\":" << resolved
           << ",\"reset_reason\":" << quote(resetReason) << ",\"source_sha\":" << quote(RENDERLAB_SOURCE_REVISION)
           << ",\"build_config\":" << quote(RENDERLAB_BUILD_CONFIG)
           << ",\"hdr_format\":" << (target.format() == GL_RGBA16F ? "\"RGBA16F\"" : "\"RGBA32F\"")
           << ",\"color\":" << quote(colorName) << ",\"depth\":" << quote(depthName)
           << ",\"peak\":" << *std::max_element(rgb.begin(), rgb.end()) << ",\"total\":" << total;
    if (resolved) {
        record << ",\"reason\":" << quote(reasonName) << ",\"accepted\":" << counts[0]
               << ",\"rejected\":" << total - counts[0] << ",\"reason_counts\":{";
        bool first = true;
        for (std::size_t i = 0; i < counts.size(); ++i) {
            if (!counts[i]) continue;
            if (!first) record << ',';
            record << '"' << i << "\":" << counts[i];
            first = false;
        }
        record << '}';
    } else {
        record << ",\"reason\":null,\"accepted\":null,\"rejected\":null,\"reason_counts\":null";
    }
    record << "}\n";

    // Each complete NDJSON line advertises only files whose writes have finished.
    writePfm(dir / colorName, w, h, true, rgb);
    writePfm(dir / depthName, w, h, false, depth);
    if (resolved) writePgm(dir / reasonName, w, h, reasons);
    auto manifest = output(dir / "frames.ndjson", std::ios::app);
    manifest << record.str();
    manifest.close();
}

} // namespace renderlab
