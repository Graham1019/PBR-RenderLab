#pragma once

#include <filesystem>

namespace renderlab {
class Environment;
void verifyIbl(const std::filesystem::path& assets, const Environment& displayEnvironment);
}
