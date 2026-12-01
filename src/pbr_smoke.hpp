#pragma once

#include <filesystem>

namespace renderlab {
class HdrTarget;
class Presenter;
class PbrScene;
enum class MaterialView;

void verifyPbrPixels(const std::filesystem::path& assets, Presenter& presenter, int width, int height);
void verifyPbrDisplay(const HdrTarget& target, const PbrScene* gallery, MaterialView mode);
void verifyGalleryData(const PbrScene& gallery, MaterialView mode, int width, int height);
} // namespace renderlab
