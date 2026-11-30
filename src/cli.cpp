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

int parseFrames(const fs::path& argument) {
    const auto text = utf8Text(argument);
    int frames = 0;
    const char* end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, frames);
    if (result.ec != std::errc{} || result.ptr != end || frames <= 0) {
        throw std::invalid_argument("--frames requires a positive integer within the int range");
    }
    return frames;
}

} // namespace

Options parseOptions(std::span<const fs::path> args) {
    Options options;
    bool hasFrames = false;
    bool hasScene = false;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const auto flag = utf8Text(args[i]);
        if (flag == "--help") {
            options.help = true;
        } else if (flag == "--smoke") {
            options.smoke = true;
        } else if (flag == "--scene") {
            if (hasScene || i + 1 == args.size()) throw std::invalid_argument("Expected one --scene NAME argument");
            const auto scene = utf8Text(args[++i]);
            if (scene == "geometry") options.scene = Scene::Geometry;
            else if (scene == "triangle") options.scene = Scene::Triangle;
            else if (scene == "assets") options.scene = Scene::Assets;
            else throw std::invalid_argument("--scene expects assets, geometry or triangle");
            hasScene = true;
        } else if (flag == "--frames") {
            if (hasFrames || i + 1 == args.size()) {
                throw std::invalid_argument("Expected one --frames N argument");
            }
            options.frames = parseFrames(args[++i]);
            hasFrames = true;
        } else if (flag == "--view") {
            if (options.view || ++i == args.size()) throw std::invalid_argument("Expected one --view MODE");
            const auto view = utf8Text(args[i]);
            if (view != "base" && view != "metallic" && view != "roughness" && view != "ao" &&
                view != "emissive" && view != "normal" && view != "mapped" && view != "uv") {
                throw std::invalid_argument("Unknown asset view: " + view);
            }
            options.view = view;
        } else if (flag == "--assets" || flag == "--model") {
            auto& path = flag == "--assets" ? options.assets : options.model;
            if (path || i + 1 == args.size() || args[i + 1].empty() ||
                utf8Text(args[i + 1]).starts_with("--")) {
                throw std::invalid_argument("Expected one path following " + flag);
            }
            path = args[++i];
        } else {
            throw std::invalid_argument("Unknown argument '" + flag + "'");
        }
    }
    if (options.model || options.view) {
        if (hasScene && options.scene != Scene::Assets)
            throw std::invalid_argument("--model and --view require the assets scene");
        options.scene = Scene::Assets;
    }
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
