#include "panorama.hpp"
#include "path_text.hpp"

#include <stb_image.h>

#include <algorithm>
#include <fstream>
#include <memory>
#include <stdexcept>

namespace renderlab {
namespace {
bool validSize(int w, int h) {
    return h >= 1 && h <= 1024 && w == h * 2;
}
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
    int w{}, h{}, channels{};
    if (!stbi_is_hdr_from_memory(encoded.data(), count) ||
        !stbi_info_from_memory(encoded.data(), count, &w, &h, &channels) || !validSize(w, h))
        throw std::runtime_error("Expected 2:1 Radiance RGBE panorama (-Y +X) up to 2048 x 1024: " + utf8Text(file));
    Panorama result{w, h, {}};
    std::unique_ptr<float, decltype(&stbi_image_free)> data(
        stbi_loadf_from_memory(encoded.data(), count, &w, &h, &channels, 3), stbi_image_free);
    if (!data || result.width != w || result.height != h)
        throw std::runtime_error("HDR decode failed: " + utf8Text(file));
    result.rgb.assign(data.get(), data.get() + std::size_t(w) * h * 3);
    validatePanorama(result);
    return result;
}
} // namespace renderlab
