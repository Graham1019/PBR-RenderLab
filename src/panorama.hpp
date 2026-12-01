#pragma once

#include <filesystem>
#include <vector>

namespace renderlab {

// Linear radiance, tightly packed RGB, row zero at the north pole.
struct Panorama {
    int width{}, height{};
    std::vector<float> rgb;
};
Panorama loadPanorama(const std::filesystem::path& file);
void validatePanorama(const Panorama& pixels);

} // namespace renderlab
