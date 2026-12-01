#include "renderer.hpp"

#import <Cocoa/Cocoa.h>

#include <iostream>

int main() {
    @autoreleasepool {
        // Drive the current process's own GLFW window. AppKit's timers also run
        // inside glfwWaitEventsTimeout while the drawable is miniaturized.
        __block int stage = 0;
        NSTimer* timer = [NSTimer scheduledTimerWithTimeInterval:0.45 repeats:YES block:^(NSTimer* sender) {
            for (NSWindow* window in NSApp.windows) {
                if (![window.title hasPrefix:@"PBR-RenderLab "]) continue;
                switch (stage) {
                case 0:
                    [window setContentSize:NSMakeSize(830, 540)];
                    ++stage;
                    break;
                case 1:
                    [window miniaturize:nil];
                    ++stage;
                    break;
                case 2:
                    if (!window.miniaturized) break;
                    [window deminiaturize:nil];
                    ++stage;
                    break;
                case 3:
                    if (window.miniaturized) break;
                    [window setContentSize:NSMakeSize(960, 620)];
                    ++stage;
                    break;
                case 4:
                    [sender invalidate];
                    [window performClose:nil];
                    ++stage;
                    break;
                }
                break;
            }
        }];
        renderlab::Options options;
        options.scene = renderlab::Scene::Pbr;
        try { renderlab::runRenderer(renderlab::assetsDirectory({}), options); }
        catch (const std::exception& e) {
            [timer invalidate];
            std::cerr << e.what() << '\n';
            return 1;
        }
        [timer invalidate];
        if (stage != 5) return 1;
        std::cout << "macOS HDR resize, miniaturize, restore and close PASS\n";
        return 0;
    }
}
