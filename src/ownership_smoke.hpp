#pragma once
#include <cstddef>
#include <filesystem>

namespace renderlab {
// Runs in the caller's current 4.1 Core context.
std::size_t verifyOwnership(const std::filesystem::path& shaderDir);
}
