#pragma once

#include <filesystem>

namespace renderlab {

// Call on the main thread. Initialization and validation errors propagate to main.
int runRenderer(const std::filesystem::path& assets, bool smoke, int frames);

} // namespace renderlab
