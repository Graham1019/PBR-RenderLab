#pragma once

#include <filesystem>

namespace renderlab {
void verifyTemporalResolve(const std::filesystem::path& assets);
void verifyTemporalMotion(const std::filesystem::path& assets);
}
