#pragma once

#include <filesystem>

namespace renderlab {
void verifyAssetPixels(const std::filesystem::path& assets, int width, int height, int displayedChecks);
}
