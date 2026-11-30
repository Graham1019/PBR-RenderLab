#pragma once

#include "asset.hpp"

#include <span>
#include <string_view>

namespace renderlab::asset_detail {

ImageData decodeImage(std::span<const std::uint8_t> bytes, std::string source,
                      std::string_view mime, std::size_t remainingBytes);
void generateTangents(MeshData& mesh);
std::size_t isolateDegenerateUVs(MeshData& mesh);
void validateTangentFaces(const MeshData& mesh);

} // namespace renderlab::asset_detail
