#include "renderer.hpp"

#import <Cocoa/Cocoa.h>

#include <iostream>
#include <stdexcept>
#include <string_view>

int main(int argc, char** argv) {
    const bool temporal = argc == 2 && std::string_view(argv[1]) == "--temporal";
    if (argc != 1 && !temporal) return 2;
    @autoreleasepool {
        // GLFW pumps Cocoa on this main thread. performClose follows the same AppKit
        // delegate path as the title bar's close button, with no accessibility grant.
        __block bool requested = false;
        NSTimer* timer = [NSTimer scheduledTimerWithTimeInterval:0.15 repeats:YES block:^(NSTimer* sender) {
            for (NSWindow* window in NSApp.windows) {
                if (!window.visible || ![window.title hasPrefix:@"PBR-RenderLab "]) continue;
                [sender invalidate];
                requested = true;
                [window performClose:nil];
                break;
            }
        }];

        renderlab::Options options;
        if (temporal) {
            options.scene = renderlab::Scene::Temporal;
            options.aa = renderlab::AaMode::Taa;
        }
        options.smoke = true;
        options.frames = 10000;
        try {
            renderlab::runRenderer(renderlab::assetsDirectory({}), options);
        } catch (const std::exception& e) {
            [timer invalidate];
            std::cout << "Renderer: " << e.what() << '\n';
            if (requested && std::string_view(e.what()) == "Window closed before smoke verification completed") {
                std::cout << "macOS system close smoke PASS\n";
                return 0;
            }
            return 1;
        }
        [timer invalidate];
        std::cerr << "Renderer completed without the early-close error\n";
        return 1;
    }
}
