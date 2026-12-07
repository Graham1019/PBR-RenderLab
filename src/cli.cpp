#include "cli.hpp"
#include "path_text.hpp"

#include <charconv>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#elif defined(_WIN32)
#include <windows.h>
#endif

namespace renderlab {
namespace fs = std::filesystem;
namespace {

fs::path executablePath() {
#if defined(__APPLE__)
    std::uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::vector<char> buffer(size);
    if (_NSGetExecutablePath(buffer.data(), &size) != 0) {
        throw std::runtime_error("Could not locate the running executable");
    }
    return fs::canonical(buffer.data());
#elif defined(_WIN32)
    std::vector<wchar_t> buffer(MAX_PATH);
    for (;;) {
        const DWORD size = static_cast<DWORD>(buffer.size());
        const DWORD count = GetModuleFileNameW(nullptr, buffer.data(), size);
        if (count == 0) {
            throw std::system_error(static_cast<int>(GetLastError()), std::system_category(),
                                    "GetModuleFileNameW");
        }
        if (count < size) {
            return fs::path(std::wstring(buffer.data(), count));
        }
        buffer.resize(buffer.size() * 2);
    }
#else
    return fs::read_symlink("/proc/self/exe");
#endif
}

int parseCount(const fs::path& argument, std::string_view flag) {
    const auto text = utf8Text(argument);
    int frames = 0;
    const char* end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, frames);
    if (result.ec != std::errc{} || result.ptr != end || frames <= 0) {
        throw std::invalid_argument(std::string(flag) + " requires a positive integer within the int range");
    }
    return frames;
}

} // namespace

Options parseOptions(std::span<const fs::path> args) {
    Options options;
    bool hasFrames = false, hasAA = false;
    bool hasScene = false;
    bool hasExposure = false;
    bool hasWarmup = false, hasSamples = false, hasScope = false;
    bool hasShadowSize = false, hasShadowFilter = false;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const auto flag = utf8Text(args[i]);
        if (flag == "--help") {
            options.help = true;
        } else if (flag == "--version") {
            options.version = true;
        } else if (flag == "--memory-check") {
            options.memoryCheck = true;
        } else if (flag == "--benchmark") {
            if (options.benchmark || ++i == args.size()) throw std::invalid_argument("Expected one --benchmark PRESET");
            const auto preset = utf8Text(args[i]);
            if (preset != "direct" && preset != "ibl" && preset != "shadow-hard" &&
                preset != "shadow-pcf" && preset != "shadow-high" && preset != "temporal-off" &&
                preset != "temporal-motion" && preset != "temporal-taa")
                throw std::invalid_argument("Unknown benchmark preset: " + preset);
            options.benchmark = preset;
        } else if (flag == "--scope") {
            if (hasScope || ++i == args.size()) throw std::invalid_argument("Expected one --scope RANGE");
            const auto scope = utf8Text(args[i]);
            if (scope != "total" && scope != "scene" && scope != "resolve" && scope != "present")
                throw std::invalid_argument("--scope expects total, scene, resolve or present");
            options.benchmarkScope = scope;
            hasScope = true;
        } else if (flag == "--warmup" || flag == "--samples") {
            auto& seen = flag == "--warmup" ? hasWarmup : hasSamples;
            if (seen || ++i == args.size()) throw std::invalid_argument("Expected one count for " + flag);
            const int count = parseCount(args[i], flag);
            if (count > 100000) throw std::invalid_argument(flag + " exceeds 100000 frames");
            (flag == "--warmup" ? options.warmup : options.samples) = count;
            seen = true;
        } else if (flag == "--no-history-clip") {
            options.historyClip = false;
        } else if (flag == "--taa" || flag == "--aa") {
            if (hasAA) throw std::invalid_argument("Choose one AA mode");
            hasAA = true;
            if (flag == "--taa") options.aa = AaMode::Taa;
            else {
                if (++i == args.size()) throw std::invalid_argument("--aa needs off, jitter-only or taa");
                const auto mode = utf8Text(args[i]);
                if (mode == "taa") options.aa = AaMode::Taa;
                else if (mode == "jitter-only") options.aa = AaMode::JitterOnly;
                else if (mode != "off") throw std::invalid_argument("Unknown AA mode: " + mode);
            }
        } else if (flag == "--motion-view") {
            if (++i == args.size()) throw std::invalid_argument("--motion-view needs velocity, validity or rejection");
            const auto key = utf8Text(args[i]);
            if (key == "velocity") options.temporalView = TemporalView::Velocity;
            else if (key == "rejection") options.temporalView = TemporalView::Rejection;
            else if (key == "validity") options.temporalView = TemporalView::Validity;
            else throw std::invalid_argument("--motion-view needs velocity, validity or rejection");
        } else if (flag == "--still") {
            options.still = true;
        } else if (flag == "--camera-track") {
            options.cameraTrack = true;
        } else if (flag == "--cut-frame") {
            if (++i == args.size()) throw std::invalid_argument("--cut-frame needs a one-based index");
            options.cutFrame = parseCount(args[i], flag);
        } else if (flag == "--sequence") {
            if (options.sequence || ++i == args.size() || args[i].empty() || utf8Text(args[i]).starts_with("--"))
                throw std::invalid_argument("--sequence needs a new output directory");
            options.sequence = args[i];
        } else if (flag == "--run-frames") {
            if (++i == args.size()) throw std::invalid_argument("--run-frames needs a frame count");
            options.runFrames = parseCount(args[i], flag);
        } else if (flag == "--extent") {
            if (++i == args.size()) throw std::invalid_argument("--extent needs WIDTHxHEIGHT");
            const auto arg = utf8Text(args[i]);
            const auto sep = arg.find('x');
            if (sep == std::string::npos) throw std::invalid_argument("--extent needs WIDTHxHEIGHT");
            options.pixelWidth = parseCount(arg.substr(0, sep), flag);
            options.pixelHeight = parseCount(arg.substr(sep+1), flag);
            if (options.pixelWidth > 8192 || options.pixelHeight > 8192)
                throw std::invalid_argument("--extent exceeds 8192 pixels per dimension");
        } else if (flag == "--smoke") {
            options.smoke = true;
        } else if (flag == "--receiver-pose") {
            if (options.receiverPose || ++i == args.size()) throw std::invalid_argument("Expected one --receiver-pose POSE");
            const auto pose = utf8Text(args[i]);
            if (pose == "orbit") options.receiverPose = ReceiverPose::Orbit;
            else if (pose == "zoom") options.receiverPose = ReceiverPose::Zoom;
            else throw std::invalid_argument("--receiver-pose expects orbit or zoom");
        } else if (flag == "--shadow-size") {
            if (hasShadowSize || ++i == args.size()) throw std::invalid_argument("Expected one --shadow-size N");
            options.shadowSize = parseCount(args[i], flag);
            if (options.shadowSize != 256 && options.shadowSize != 512 &&
                options.shadowSize != 1024 && options.shadowSize != 2048)
                throw std::invalid_argument("--shadow-size requires 256, 512, 1024 or 2048");
            hasShadowSize = true;
        } else if (flag == "--shadow-filter") {
            if (hasShadowFilter || ++i == args.size()) throw std::invalid_argument("Expected one --shadow-filter MODE");
            const auto mode = utf8Text(args[i]);
            if (mode == "off") options.shadowFilter = ShadowFilter::Off;
            else if (mode == "hard") options.shadowFilter = ShadowFilter::Hard;
            else if (mode == "pcf") options.shadowFilter = ShadowFilter::Pcf;
            else throw std::invalid_argument("--shadow-filter expects off, hard or pcf");
            hasShadowFilter = true;
        } else if (flag == "--shadow") {
            options.shadow = true;
        } else if (flag == "--ibl") {
            options.ibl = true;
        } else if (flag == "--no-normal-map") {
            options.normalMap = false;
        } else if (flag == "--scene") {
            if (hasScene || i + 1 == args.size()) throw std::invalid_argument("Expected one --scene NAME argument");
            const auto scene = utf8Text(args[++i]);
            if (scene == "geometry") options.scene = Scene::Geometry;
            else if (scene == "triangle") options.scene = Scene::Triangle;
            else if (scene == "assets") options.scene = Scene::Assets;
            else if (scene == "temporal") options.scene = Scene::Temporal;
            else if (scene == "pbr") options.scene = Scene::Pbr;
            else throw std::invalid_argument("--scene expects temporal, pbr, assets, geometry or triangle");
            hasScene = true;
        } else if (flag == "--frames") {
            if (hasFrames || i + 1 == args.size()) {
                throw std::invalid_argument("Expected one --frames N argument");
            }
            options.frames = parseCount(args[++i], flag);
            hasFrames = true;
        } else if (flag == "--ev") {
            if (hasExposure || ++i == args.size()) throw std::invalid_argument("Expected one --ev VALUE");
            const auto value = utf8Text(args[i]);
            std::size_t length{};
            try { options.ev = std::stof(value, &length); }
            catch (const std::exception&) { throw std::invalid_argument("--ev requires a number in [-4,4]"); }
            if (length != value.size() || !(options.ev >= -4 && options.ev <= 4))
                throw std::invalid_argument("--ev requires a number in [-4,4]");
            hasExposure = true;
        } else if (flag == "--view") {
            if (options.view || ++i == args.size()) throw std::invalid_argument("Expected one --view MODE");
            const auto view = utf8Text(args[i]);
            if (view != "base" && view != "metallic" && view != "roughness" && view != "ao" &&
                view != "emissive" && view != "normal" && view != "mapped" && view != "uv" &&
                view != "shadow-depth" && view != "ibl-diffuse" && view != "ibl-specular" && view != "lit" && view != "diffuse" && view != "specular" && view != "f0") {
                throw std::invalid_argument("Unknown asset view: " + view);
            }
            options.view = view;
        } else if (flag == "--assets" || flag == "--model" || flag == "--capture" || flag == "--output") {
            auto& path = flag == "--assets" ? options.assets : flag == "--model" ? options.model :
                         flag == "--output" ? options.output : options.capture;
            if (path || i + 1 == args.size() || args[i + 1].empty() ||
                utf8Text(args[i + 1]).starts_with("--")) {
                throw std::invalid_argument("Expected one path following " + flag);
            }
            path = args[++i];
        } else {
            throw std::invalid_argument("Unknown argument '" + flag + "'");
        }
    }
    const bool customTimeline = !options.historyClip || options.sequence || options.cutFrame || hasAA || options.still || options.cameraTrack || options.runFrames ||
        options.pixelWidth || options.temporalView != TemporalView::Color;
    if (customTimeline && (options.memoryCheck || options.benchmark || options.receiverPose))
        throw std::invalid_argument("Experiment and receiver fixtures use fixed settings");
    if (options.runFrames && options.smoke) throw std::invalid_argument("Choose --run-frames or --smoke");
    if (!options.benchmark && (hasWarmup || hasSamples || options.output))
        throw std::invalid_argument("--warmup, --samples and --output require --benchmark");
    const bool temporalBenchmark = options.benchmark && options.benchmark->starts_with("temporal-");
    if (hasScope && !temporalBenchmark) throw std::invalid_argument("--scope requires a temporal benchmark");
    if (options.benchmarkScope == "resolve" && options.benchmark != "temporal-taa")
        throw std::invalid_argument("The resolve pass requires --benchmark temporal-taa");
    if (options.benchmark || options.memoryCheck) {
        if (hasScene || options.view || options.model || options.ibl || options.shadow || hasShadowSize ||
            hasShadowFilter || hasExposure || !options.normalMap || options.capture || options.smoke || hasFrames || options.receiverPose ||
            (options.benchmark && options.memoryCheck))
            throw std::invalid_argument("Use the experiment or memory check with its fixed scene settings");
        if (options.benchmark) {
            if (!options.output || (options.output->extension() != ".json" && options.output->extension() != ".csv"))
                throw std::invalid_argument("--benchmark requires --output FILE.json or FILE.csv");
            options.view = "lit";
            if (temporalBenchmark) {
                options.scene = Scene::Temporal;
                options.aa = *options.benchmark == "temporal-taa" ? AaMode::Taa : AaMode::Off;
                return options;
            }
            options.scene = Scene::Pbr;
            options.ibl = *options.benchmark != "direct";
            options.shadow = true; // Keep the receiver in every performance preset.
            options.shadowFilter = *options.benchmark == "shadow-hard" ? ShadowFilter::Hard :
                options.benchmark->starts_with("shadow-") ? ShadowFilter::Pcf : ShadowFilter::Off;
            options.shadowSize = *options.benchmark == "shadow-high" ? 2048 : 512;
        }
        return options;
    }
    if ((hasShadowSize || hasShadowFilter) && !options.shadow)
        throw std::invalid_argument("Shadow settings require --shadow");
    if (!hasScene && (options.model || options.view)) options.scene = Scene::Assets;
    if (!hasScene && (options.ibl || options.shadow) && !options.model && !options.view) options.scene = Scene::Pbr;
    const bool motionPreview = options.temporalView != TemporalView::Color;
    if (!hasScene && (hasAA || motionPreview) && !options.model && !options.view) options.scene = Scene::Pbr;
    if (!hasAA && (options.scene == Scene::Temporal || options.temporalView == TemporalView::Rejection))
        options.aa = AaMode::Taa;
    if (options.temporalView == TemporalView::Rejection && options.aa != AaMode::Taa)
        throw std::invalid_argument("The history rejection preview requires TAA");
    if (!options.historyClip && options.aa != AaMode::Taa)
        throw std::invalid_argument("--no-history-clip requires TAA");
    if ((options.aa != AaMode::Off || motionPreview) && !options.view) options.view = "lit";
    const bool materialScene = options.scene == Scene::Pbr || options.scene == Scene::Assets || options.scene == Scene::Temporal;
    if (options.sequence && (options.scene != Scene::Temporal || !options.runFrames ||
        (options.view && options.view != "lit") || options.shadowPreview || options.view == "shadow-depth"))
        throw std::invalid_argument("--sequence requires --scene temporal --run-frames N in Lit");
    if (options.cutFrame && options.scene != Scene::Temporal)
        throw std::invalid_argument("--cut-frame requires --scene temporal");
    if (hasAA && !materialScene) throw std::invalid_argument("AA requires a material scene");
    if (options.temporalView != TemporalView::Color && !materialScene)
        throw std::invalid_argument("Motion diagnostics require a material scene");
    if ((options.still || options.cameraTrack) && options.scene != Scene::Temporal)
        throw std::invalid_argument("The deterministic timeline requires --scene temporal");
    if ((options.ibl || options.shadow) && !materialScene)
        throw std::invalid_argument("--ibl and --shadow require a material scene");
    if ((options.view == "ibl-diffuse" || options.view == "ibl-specular") && !options.ibl)
        throw std::invalid_argument("IBL component views require --ibl");
    if (options.view == "shadow-depth") {
        if (!options.shadow) throw std::invalid_argument("Shadow depth preview requires --shadow");
        options.shadowPreview = true;
        options.view = "lit";
    }
    if ((options.ibl || options.shadow) && !options.view) options.view = "lit";
    if (!options.normalMap && options.scene != Scene::Assets)
        throw std::invalid_argument("--no-normal-map requires the assets scene");
    if (options.model && options.scene != Scene::Assets)
        throw std::invalid_argument("--model requires the assets scene");
    if ((options.view || hasExposure) && !materialScene)
        throw std::invalid_argument("--view and --ev require a material scene");
    if (options.capture && !options.smoke)
        throw std::invalid_argument("--capture requires --smoke");
    if (options.receiverPose && (!options.smoke || options.scene != Scene::Pbr || !options.shadow ||
        options.view != "lit" || options.shadowPreview || options.ibl || hasShadowSize || hasShadowFilter || hasExposure))
        throw std::invalid_argument("--receiver-pose requires a lit --scene pbr --shadow --smoke with default lighting and shadow settings");
    if (hasFrames && !options.smoke) {
        throw std::invalid_argument("--frames requires --smoke");
    }
    return options;
}

fs::path assetsDirectory(const std::optional<fs::path>& overridePath) {
    if (overridePath) {
        return fs::absolute(*overridePath);
    }
    return executablePath().parent_path() / "assets";
}

} // namespace renderlab
