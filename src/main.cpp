#include "cli.hpp"
#include "renderer.hpp"
#include "source_version.hpp"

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
        if (options.version) {
            std::cout << "source_sha=" << RENDERLAB_SOURCE_REVISION << "\nbuild_config=" << RENDERLAB_BUILD_CONFIG << '\n';
            return 0;
        }
        if (options.help) {
            std::cout << "Usage: pbr_renderlab [--scene NAME] [--assets DIRECTORY] [--model PATH] [--view MODE] [--ibl] [--shadow] [--ev VALUE] [--smoke [--frames N] [--capture FILE.ppm]]\n"
                         "       pbr_renderlab --help\n"
                         "  --scene NAME        geometry (default), triangle, assets, pbr or temporal\n"
                         "  --taa / --aa MODE   off, jitter-only or taa (temporal defaults to taa)\n"
                         "  --no-history-clip   Compare TAA with its 3x3 RGB history clamp disabled\n"
                         "  --motion-view MODE   velocity (pixels/frame), validity or rejection in Lit material scenes\n"
                         "  --still / --camera-track  Pause the temporal simulation or enable its orbit path\n"
                         "  --sequence NEW_DIR   Save linear HDR/depth sequence with --scene temporal --run-frames N\n"
                         "  --cut-frame N        Jump to a second camera pose on frame N (one-based)\n"
                         "  --extent WxH        Fixed drawable pixels for comparison captures\n"
                         "  --run-frames N      Exit the ordinary UI loop after N drawn frames\n"
                         "  --assets DIRECTORY  Runtime asset root (default: assets beside executable)\n"
                         "  --model PATH        Import a static glTF/GLB and select the assets scene\n"
                         "  --view MODE         Material view: lit, diffuse, specular, f0, base, metallic, roughness, ao, emissive, normal, mapped, uv\n"
                         "  --smoke             Draw and check pixels in a real OpenGL context\n"
                         "  --receiver-pose POSE  With --scene pbr --shadow --smoke, check an orbit or zoom view of the single sphere and receiver\n"
                         "  --ibl               Bake and enable static environment light (ibl-diffuse, ibl-specular views)\n"
                         "  --shadow            Enable directional shadows and controls; --view shadow-depth previews the map\n"
                         "  --shadow-filter MODE  off, hard or pcf (default); --shadow-size N: 256/512/1024/2048\n"
                         "  --no-normal-map     Start imported asset with normal mapping disabled\n"
                         "  --ev VALUE          Initial lighting exposure in stops [-4,4], default 0\n"
                         "  --capture FILE.ppm  Write the final smoke frame before UI and test fixtures\n"
                         "  --frames N          Exit after N smoke frames (positive integer, default 3)\n"
                         "  --benchmark PRESET  Fixed 800x600: direct, ibl, shadow-hard, shadow-pcf, shadow-high, temporal-off, temporal-motion or temporal-taa\n"
                         "  --scope RANGE       Temporal benchmark interval: total (default), scene, resolve (TAA only) or present\n"
                         "  --warmup N --samples N --output FILE.json  Write both frame CSV and JSON summary\n"
                         "  --memory-check      Exercise model switches, resource budgets and failure recovery\n"
                         "  --version           Show the source revision and build configuration without a window\n"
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
