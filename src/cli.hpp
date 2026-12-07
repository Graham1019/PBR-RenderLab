#pragma once

#include <filesystem>
#include <optional>
#include <span>
#include <string>

namespace renderlab {

enum class ShadowFilter { Off, Hard, Pcf };
enum class Scene { Geometry, Triangle, Assets, Pbr, Temporal };
enum class AaMode { Off, JitterOnly, Taa };
enum class TemporalView { Color, Velocity, Validity, Rejection };
enum class ReceiverPose { Orbit, Zoom };

struct Options {
    Scene scene = Scene::Geometry;
    bool help = false;
    bool version = false;
    bool smoke = false;
    std::optional<ReceiverPose> receiverPose;
    bool traceTemporal = false; // Used by the native window regression probe.
    bool historyClip = true;
    AaMode aa = AaMode::Off;
    TemporalView temporalView = TemporalView::Color;
    bool still = false;
    bool cameraTrack = false;
    int runFrames = 0, cutFrame = 0;
    std::optional<std::filesystem::path> sequence;
    int pixelWidth = 0, pixelHeight = 0;
    bool ibl = false;
    bool shadow = false;
    bool shadowPreview = false;
    ShadowFilter shadowFilter = ShadowFilter::Pcf;
    int shadowSize = 1024;
    bool normalMap = true;
    bool memoryCheck = false;
    std::optional<std::string> benchmark;
    std::string benchmarkScope = "total";
    int warmup = 24, samples = 96;
    std::optional<std::filesystem::path> output;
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
