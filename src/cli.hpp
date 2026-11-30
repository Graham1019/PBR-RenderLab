#pragma once

#include <filesystem>
#include <optional>
#include <span>
#include <string>

namespace renderlab {

enum class Scene { Geometry, Triangle, Assets, Pbr };

struct Options {
    Scene scene = Scene::Geometry;
    bool help = false;
    bool smoke = false;
    bool ibl = false;
    bool normalMap = true;
    int frames = 3;
    float ev = 0;
    std::optional<std::filesystem::path> capture;
    std::optional<std::filesystem::path> assets;
    std::optional<std::filesystem::path> model;
    std::optional<std::string> view;
};

Options parseOptions(std::span<const std::filesystem::path> args);
std::filesystem::path assetsDirectory(const std::optional<std::filesystem::path>& overridePath);

} // namespace renderlab
