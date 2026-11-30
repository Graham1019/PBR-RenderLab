#include "cli.hpp"
#include "renderer.hpp"

#include <exception>
#include <iostream>
#include <stdexcept>
#include <vector>

// MSVC's wide entry point preserves native Unicode paths supplied by the shell.
#ifdef _WIN32
int wmain(int argc, wchar_t* argv[]) {
#else
int main(int argc, char* argv[]) {
#endif
    try {
        const std::vector<std::filesystem::path> args(argv + 1, argv + argc);
        const auto options = renderlab::parseOptions(args);
        if (options.help) {
            std::cout << "Usage: pbr_renderlab [--scene NAME] [--assets DIRECTORY] [--model PATH] [--view MODE] [--smoke [--frames N]]\n"
                         "       pbr_renderlab --help\n"
                         "  --scene NAME        geometry (default), assets, or triangle\n"
                         "  --assets DIRECTORY  Runtime asset root (default: assets beside executable)\n"
                         "  --model PATH        Import a static glTF/GLB and select the assets scene\n"
                         "  --view MODE         Asset view: base, metallic, roughness, ao, emissive, normal, mapped, uv\n"
                         "  --smoke             Draw and check pixels in a real OpenGL context\n"
                         "  --frames N          Exit after N smoke frames (positive integer, default 3)\n"
                         "  --help              Print usage without opening a window\n";
            return 0;
        }
        return renderlab::runRenderer(renderlab::assetsDirectory(options.assets), options);
    } catch (const std::invalid_argument& error) {
        std::cerr << "Error: " << error.what() << "\nSee --help for usage.\n";
        return 2;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return 1;
    }
}
