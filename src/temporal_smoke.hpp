#pragma once

#include <filesystem>

namespace renderlab {
void verifyTemporalReprojection(const std::filesystem::path& assets);
void verifyTemporalResolve(const std::filesystem::path& assets);
void verifyTemporalMotion(const std::filesystem::path& assets);
}
