#include "asset_internal.hpp"

#include <stb_image.h>

#include <algorithm>
#include <array>
#include <limits>
#include <memory>
#include <stdexcept>

namespace renderlab::asset_detail {
namespace {

std::uint32_t bigEndian(std::span<const std::uint8_t> bytes) {
    return (std::uint32_t(bytes[0]) << 24) | (std::uint32_t(bytes[1]) << 16) |
           (std::uint32_t(bytes[2]) << 8) | bytes[3];
}

constexpr auto crcTable() {
    std::array<std::uint32_t, 256> result{};
    for (unsigned i = 0; i < result.size(); ++i) {
        unsigned crc = i;
        for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0u);
        result[i] = crc;
    }
    return result;
}

void validatePng(std::span<const std::uint8_t> bytes) {
    static constexpr auto table = crcTable();
    bytes = bytes.subspan(8);
    while (bytes.size() >= 12) {
        const auto length = bigEndian(bytes);
        if (length > bytes.size() - 12) break;
        const auto chunk = bytes.subspan(4, 4 + length);
        std::uint32_t crc = 0xffffffffu;
        for (auto byte : chunk) crc = table[(crc ^ byte) & 255] ^ (crc >> 8);
        if ((~crc) != bigEndian(bytes.subspan(8 + length)))
            throw std::runtime_error("corrupt PNG chunk checksum");
        bytes = bytes.subspan(12 + length);
        if (chunk.size() == 4 && std::equal(chunk.begin(), chunk.end(), "IEND") && bytes.empty()) return;
    }
    throw std::runtime_error("truncated or invalid PNG chunk sequence");
}

} // namespace

ImageData decodeImage(std::span<const std::uint8_t> bytes, std::string source,
                      std::string_view mime, std::size_t remainingBytes) {
    try {
        constexpr std::array<std::uint8_t, 8> signature{137,80,78,71,13,10,26,10};
        if (bytes.empty() || bytes.size() > std::numeric_limits<int>::max())
            throw std::runtime_error("invalid encoded image size");
        const bool png = bytes.size() >= 8 && std::equal(signature.begin(), signature.end(), bytes.begin());
        const bool jpeg = bytes.size() >= 4 && bytes[0] == 255 && bytes[1] == 216 &&
                          bytes[bytes.size()-2] == 255 && bytes.back() == 217;
        if (!((png && (mime.empty() || mime == "image/png")) ||
              (jpeg && (mime.empty() || mime == "image/jpeg"))))
            throw std::runtime_error("expected PNG or complete JPEG matching mimeType");
        if (png) validatePng(bytes);
        ImageData result;
        int channels{};
        const int size = static_cast<int>(bytes.size());
        if (!stbi_info_from_memory(bytes.data(), size, &result.width, &result.height, &channels) ||
            result.width < 1 || result.height < 1 || result.width > 8192 || result.height > 8192)
            throw std::runtime_error("invalid image dimensions");
        const auto pixelBytes = std::size_t(result.width) * result.height * 4;
        if (pixelBytes > remainingBytes || pixelBytes > 64u * 1024 * 1024)
            throw std::runtime_error("decoded image size exceeds budget");
        const int expectedWidth = result.width, expectedHeight = result.height;
        std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels(
            stbi_load_from_memory(bytes.data(), size, &result.width, &result.height, &channels, STBI_rgb_alpha),
            stbi_image_free);
        if (!pixels) throw std::runtime_error("image decode failed");
        if (result.width != expectedWidth || result.height != expectedHeight)
            throw std::runtime_error("decoded dimensions differ from image header");
        result.rgba.assign(pixels.get(), pixels.get() + pixelBytes);
        result.source = std::move(source);
        return result;
    } catch (const std::exception& error) {
        throw std::runtime_error("image " + source + ": " + error.what());
    }
}

} // namespace renderlab::asset_detail
