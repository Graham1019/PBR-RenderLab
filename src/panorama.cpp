#include "panorama.hpp"
#include "path_text.hpp"

#include <stb_image.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <memory>
#include <stdexcept>

namespace renderlab {
namespace {
bool validSize(int w, int h) {
    return h >= 1 && h <= 1024 && w == h * 2;
}

// stb's memory decoder substitutes zero at EOF. Preserve the same RGBE decoder and
// flag a request for the next byte after the final (possibly short) buffered read.
struct HdrInput {
    const std::vector<stbi_uc>& bytes;
    int pos{};
    bool overread{};

    static int read(void* user, char* destination, int count) {
        auto& input = *static_cast<HdrInput*>(user);
        const int available = static_cast<int>(input.bytes.size()) - input.pos;
        const int size = std::min(count,available);
        if (size > 0) std::memcpy(destination,input.bytes.data()+input.pos,static_cast<std::size_t>(size));
        else if (count > 0) input.overread = true;
        input.pos += size;
        return size;
    }
    static void skip(void* user, int offset) {
        auto& input = *static_cast<HdrInput*>(user);
        const int end = static_cast<int>(input.bytes.size());
        if (offset < -input.pos || offset > end-input.pos) input.overread = true;
        else input.pos += offset;
    }
    static int eof(void* user) {
        const auto& input = *static_cast<HdrInput*>(user);
        return input.pos == static_cast<int>(input.bytes.size());
    }
};
constexpr stbi_io_callbacks hdrCallbacks{HdrInput::read,HdrInput::skip,HdrInput::eof};
} // namespace

void validatePanorama(const Panorama& p) {
    if (!validSize(p.width, p.height) || p.rgb.size() != std::size_t(p.width) * p.height * 3)
        throw std::invalid_argument("Expected packed 2:1 RGB panorama up to 2048 x 1024");
    if (!std::all_of(p.rgb.begin(), p.rgb.end(), [](float c) { return c >= 0 && c <= 60000; }))
        throw std::invalid_argument("Environment requires finite linear RGB radiance in [0,60000]");
}

Panorama loadPanorama(const std::filesystem::path& file) {
    constexpr std::streamoff maxBytes = 32 * 1024 * 1024;
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    const std::streamoff bytes = input.tellg();
    if (!input || bytes <= 0 || bytes > maxBytes)
        throw std::runtime_error("Cannot open HDR panorama or file exceeds 32 MiB: " + utf8Text(file));
    std::vector<stbi_uc> encoded(static_cast<std::size_t>(bytes));
    input.seekg(0);
    if (!input.read(reinterpret_cast<char*>(encoded.data()), bytes))
        throw std::runtime_error("Cannot read HDR panorama: " + utf8Text(file));
    const auto count = static_cast<int>(bytes);
    const auto info = stbi_info2_from_memory(encoded.data(), count);
    if (info.type != STBI_type_hdr || !validSize(info.x, info.y))
        throw std::runtime_error("Expected 2:1 Radiance RGBE panorama (-Y +X) up to 2048 x 1024: " + utf8Text(file));
    Panorama result{info.x, info.y, {}};
    HdrInput reader{encoded};
    int w{}, h{}, channels{};
    std::unique_ptr<float, decltype(&stbi_image_free)> data(
        stbi_loadf_from_callbacks(&hdrCallbacks, &reader, &w, &h, &channels, 3), stbi_image_free);
    if (reader.overread) throw std::runtime_error("Truncated HDR pixel data: " + utf8Text(file));
    if (!data || result.width != w || result.height != h)
        throw std::runtime_error("HDR decode failed: " + utf8Text(file));
    result.rgb.assign(data.get(), data.get() + std::size_t(w) * h * 3);
    validatePanorama(result);
    return result;
}
} // namespace renderlab
