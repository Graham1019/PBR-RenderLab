#pragma once

#include <filesystem>

namespace renderlab {
void verifyTemporalTargets(const std::filesystem::path& assets);
void verifyTemporalClip(const std::filesystem::path& assets);
void verifyTemporalReprojection(const std::filesystem::path& assets);
void verifyTemporalResolve(const std::filesystem::path& assets);
void verifyTemporalMotion(const std::filesystem::path& assets);
}
