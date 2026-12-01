#include "cli.hpp"

#include <initializer_list>
#include <iostream>
#include <stdexcept>
#include <string>

namespace fs = std::filesystem;
namespace {

using Arguments = std::initializer_list<fs::path>;

void check(bool passed, const char* message) {
    if (!passed) {
        throw std::runtime_error(message);
    }
}

void expectInvalid(Arguments args, const char* description) {
    try {
        renderlab::parseOptions(args);
    } catch (const std::invalid_argument&) {
        return;
    }
    throw std::runtime_error(std::string("Expected rejection of ") + description);
}

void testOptions() {
    check(renderlab::parseOptions({}).scene == renderlab::Scene::Geometry, "Default scene must be geometry");
    const Arguments triangle = {"--scene", "triangle", "--smoke"};
    const Arguments geometry = {"--scene", "geometry"};
    check(renderlab::parseOptions(triangle).scene == renderlab::Scene::Triangle, "Select triangle regression");
    check(renderlab::parseOptions(geometry).scene == renderlab::Scene::Geometry, "Select geometry explicitly");
    const Arguments velocity = {"--scene", "assets", "--motion-view", "velocity"};
    const auto assetMotion = renderlab::parseOptions(velocity);
    check(assetMotion.scene == renderlab::Scene::Assets && assetMotion.view == "lit" &&
          assetMotion.aa == renderlab::AaMode::Off, "Asset motion preview enables the Lit MRT without jitter");
    const Arguments rejection = {"--motion-view", "rejection"};
    const auto rejectedHistory = renderlab::parseOptions(rejection);
    check(rejectedHistory.scene == renderlab::Scene::Pbr && rejectedHistory.view == "lit" &&
          rejectedHistory.aa == renderlab::AaMode::Taa, "Rejection preview selects Lit history");
    expectInvalid({"--motion-view", "rejection", "--aa", "off"}, "rejection and explicit AA off");
    const Arguments ibl = {"--ibl"};
    check(renderlab::parseOptions(ibl).scene == renderlab::Scene::Pbr && renderlab::parseOptions(ibl).view == "lit",
          "IBL opens the lit gallery");
    expectInvalid({"--scene", "triangle", "--ibl"}, "IBL on the triangle");
    expectInvalid({"--view", "ibl-specular"}, "environment view without environment");
    const Arguments shadow = {"--scene", "pbr", "--shadow", "--view", "shadow-depth"};
    check(renderlab::parseOptions(shadow).shadowPreview, "Shadow depth preview selects a lit material scene");
    expectInvalid({"--view", "shadow-depth"}, "shadow preview without a depth pass");
    expectInvalid({"--scene", "geometry", "--shadow"}, "shadow pass on M1 geometry");
    expectInvalid({"--shadow-size", "256"}, "shadow size without shadow scene");
    expectInvalid({"--shadow", "--shadow-size", "300"}, "unsupported shadow map size");
    expectInvalid({"--shadow", "--shadow-filter", "vsm"}, "unsupported shadow filter");
    const Arguments hardShadow = {"--shadow", "--shadow-filter", "hard", "--shadow-size", "512"};
    const auto hard = renderlab::parseOptions(hardShadow);
    check(hard.shadowFilter == renderlab::ShadowFilter::Hard && hard.shadowSize == 512, "hard shadow preset");
    const Arguments orbit = {"--scene","pbr","--shadow","--smoke","--receiver-pose","orbit"};
    check(renderlab::parseOptions(orbit).receiverPose == renderlab::ReceiverPose::Orbit, "Single-sphere receiver smoke view");
    expectInvalid({"--shadow","--receiver-pose","orbit"}, "receiver check without smoke");
    expectInvalid({"--scene","assets","--shadow","--smoke","--receiver-pose","zoom"}, "receiver check on an asset");
    expectInvalid({"--scene","pbr","--smoke","--receiver-pose","zoom"}, "receiver check without a receiver");
    expectInvalid({"--shadow","--smoke","--receiver-pose","front"}, "unknown receiver pose");
    expectInvalid({"--shadow","--smoke","--view","shadow-depth","--receiver-pose","orbit"}, "receiver check on a preview");
    expectInvalid({"--memory-check","--receiver-pose","zoom"}, "receiver pose during a memory check");
    const Arguments perf = {"--benchmark","shadow-pcf","--samples","10","--output","sample.json"};
    const auto experiment = renderlab::parseOptions(perf);
    check(experiment.samples == 10 && experiment.warmup == 24 && experiment.shadowSize == 512 &&
          experiment.shadow && experiment.ibl && experiment.shadowFilter == renderlab::ShadowFilter::Pcf,
          "Fixed experiment resources");
    const Arguments taaArgs = {"--benchmark","temporal-taa","--scope","resolve","--output","taa.json"};
    const auto taaExperiment = renderlab::parseOptions(taaArgs);
    check(taaExperiment.scene == renderlab::Scene::Temporal && taaExperiment.view == "lit" &&
          taaExperiment.aa == renderlab::AaMode::Taa && taaExperiment.benchmarkScope == "resolve" &&
          !taaExperiment.shadow && !taaExperiment.ibl, "TAA-only resolve experiment");
    const Arguments motionArgs = {"--benchmark","temporal-motion","--output","motion.csv"};
    const auto motionExperiment = renderlab::parseOptions(motionArgs);
    check(motionExperiment.aa == renderlab::AaMode::Off && motionExperiment.benchmarkScope == "total",
          "Motion-only comparison uses zero jitter and the default total interval");
    expectInvalid({"--scope","scene"}, "pass timing requires a temporal benchmark");
    expectInvalid({"--benchmark","direct","--scope","total","--output","x.json"}, "legacy benchmark scope");
    expectInvalid({"--benchmark","temporal-off","--scope","resolve","--output","x.json"}, "unexecuted resolve");
    expectInvalid({"--benchmark","temporal-taa","--scope","frame","--output","x.json"}, "unknown timing interval");
    expectInvalid({"--benchmark","temporal-taa","--aa","off","--output","x.json"}, "temporal workload override");
    expectInvalid({"--benchmark","direct","--smoke","--output","x.json"}, "readback during sampling");
    expectInvalid({"--benchmark","direct"}, "missing result path");
    expectInvalid({"--samples","10"}, "samples without a benchmark");
    expectInvalid({"--benchmark","fast","--output","x.json"}, "unknown preset");
    expectInvalid({"--benchmark","ibl","--output","x.json","--scene","pbr"}, "interactive overrides");
    expectInvalid({"--benchmark","direct","--samples","100001","--output","x.csv"}, "run over frame budget");
    expectInvalid({"--memory-check","--ibl"}, "memory fixture with a scene override");
    const Arguments pbr = {"--scene", "pbr", "--view", "specular", "--ev", "-1.5"};
    const auto gallery = renderlab::parseOptions(pbr);
    check(gallery.scene == renderlab::Scene::Pbr && gallery.ev == -1.5f && gallery.view == "specular",
          "PBR view and exposure");
    expectInvalid({"--ev", "nan", "--scene", "pbr"}, "non-finite exposure");
    expectInvalid({"--ev", "5", "--scene", "pbr"}, "exposure outside UI range");
    expectInvalid({"--scene", "pbr", "--model", "b.glb"}, "model in procedural scene");
    expectInvalid({"--capture", "a.ppm"}, "capture without smoke");
    expectInvalid({"--scene"}, "missing scene name");
    expectInvalid({"--scene", "sphere"}, "unknown scene name");
    expectInvalid({"--scene", "triangle", "--scene", "geometry"}, "repeated scene option");
    const Arguments model = {"--model", fs::path(u8"模型 A.glb"), "--view", "mapped"};
    const auto imported = renderlab::parseOptions(model);
    check(imported.scene == renderlab::Scene::Assets && imported.model == fs::path(u8"模型 A.glb")
              && imported.view == "mapped", "Model selects assets and preserves native path");
    expectInvalid({"--scene", "triangle", "--model", "a.glb"}, "model with triangle scene");
    expectInvalid({"--view", "pbr"}, "unknown material view");
    expectInvalid({"--model", "a.glb", "--model", "b.gltf"}, "duplicate model");
    expectInvalid({"--unknown"}, "unknown option");
    expectInvalid({"--smoke", "--frames"}, "missing frame count");
    expectInvalid({"--smoke", "--frames", "0"}, "zero frames");
    expectInvalid({"--smoke", "--frames", "-1"}, "negative frames");
    expectInvalid({"--smoke", "--frames", "3xyz"}, "partially parsed count");
    expectInvalid({"--smoke", "--frames", "1000000000000000000000"}, "overflowing count");
    expectInvalid({"--frames", "3"}, "count without smoke mode");
    expectInvalid({"--assets", "--smoke"}, "missing directory before another option");
    expectInvalid({"--assets", ""}, "empty directory");
    expectInvalid({"--assets", "a", "--assets", "b"}, "conflicting asset roots");
    const Arguments valid = {"--frames", "7", "--assets", "my assets", "--smoke"};
    const auto parsed = renderlab::parseOptions(valid);
    check(parsed.smoke && parsed.frames == 7 && parsed.assets == fs::path("my assets"),
          "Combined options must preserve frame count and asset path");
}

void testAssetLocation(const fs::path& executable) {
    const fs::path binaryDir = fs::canonical(executable).parent_path();
    fs::current_path(fs::temp_directory_path());
    const fs::path deployed = renderlab::assetsDirectory(std::nullopt);
    check(deployed.filename() == "assets" && fs::equivalent(deployed.parent_path(), binaryDir),
          "Changing cwd must preserve the executable-relative asset directory");
    const fs::path relative = fs::path(u8"\u8d44\u6e90 with spaces") / "textures";
    const Arguments args = {"--assets", relative};
    const auto parsed = renderlab::parseOptions(args);
    check(renderlab::assetsDirectory(parsed.assets) == fs::current_path() / relative,
          "Explicit relative Unicode paths must resolve against the launch cwd");
    const auto absolute = binaryDir / "override assets";
    check(renderlab::assetsDirectory(absolute) == absolute,
          "Absolute overrides must survive a cwd change");
}

} // namespace

#ifdef _WIN32
int wmain(int, wchar_t* argv[]) {
#else
int main(int, char* argv[]) {
#endif
    try {
        testOptions();
        testAssetLocation(argv[0]);
        std::cout << "CLI parsing and asset location checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "CLI test failed: " << error.what() << '\n';
        return 1;
    }
}
