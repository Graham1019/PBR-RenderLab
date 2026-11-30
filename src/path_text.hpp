#pragma once

#include <filesystem>
#include <string>

namespace renderlab {

// Convert text for logs and command-line option comparisons. File I/O uses native paths.
inline std::string utf8Text(const std::filesystem::path& path) {
    const auto bytes = path.u8string();
    return {bytes.begin(), bytes.end()};
}

} // namespace renderlab
