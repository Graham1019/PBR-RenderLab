#pragma once

#include <filesystem>
#include <optional>
#include <span>

namespace renderlab {

enum class Scene { Geometry, Triangle };

struct Options {
    Scene scene = Scene::Geometry;
    bool help = false;
    bool smoke = false;
    int frames = 3;
    std::optional<std::filesystem::path> assets;
};

Options parseOptions(std::span<const std::filesystem::path> args);
std::filesystem::path assetsDirectory(const std::optional<std::filesystem::path>& overridePath);

} // namespace renderlab
