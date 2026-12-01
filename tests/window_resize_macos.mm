#include "renderer.hpp"

#import <Cocoa/Cocoa.h>

#include <iostream>
#include <string_view>

namespace {
// NSView dispatch keeps the events inside our own GLFW content view. The real
// cursor need not move. The cursor-enter callback selects this window in ImGui.
void moveTo(NSWindow* window, CGFloat x, CGFloat topY) {
    NSPoint point = NSMakePoint(x, window.contentView.bounds.size.height - topY);
    NSEvent* enter = [NSEvent enterExitEventWithType:NSEventTypeMouseEntered location:point modifierFlags:0
        timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:window.windowNumber context:nil
        eventNumber:0 trackingNumber:0 userData:nullptr];
    [window.contentView mouseEntered:enter];
    NSEvent* move = [NSEvent mouseEventWithType:NSEventTypeMouseMoved location:point modifierFlags:0
        timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:window.windowNumber context:nil
        eventNumber:0 clickCount:0 pressure:0];
    [window.contentView mouseMoved:move];
}

void wheel(NSWindow* window) {
    CGEventRef scroll = CGEventCreateScrollWheelEvent(nullptr, kCGScrollEventUnitLine, 1, 1);
    if (!scroll) return;
    [window.contentView scrollWheel:[NSEvent eventWithCGEvent:scroll]];
    CFRelease(scroll);
}

void sendKey(NSWindow* window, unsigned short code, NSString* character) {
    // Deliver both transitions to the GLFW content view in this process.
    for (const auto kind : {NSEventTypeKeyDown, NSEventTypeKeyUp}) {
        NSEvent* event = [NSEvent keyEventWithType:kind location:NSZeroPoint modifierFlags:0
            timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:window.windowNumber context:nil
            characters:character charactersIgnoringModifiers:character isARepeat:NO keyCode:code];
        if (kind == NSEventTypeKeyDown) [window.contentView keyDown:event];
        else [window.contentView keyUp:event];
    }
}
}

int main(int argc, char** argv) {
    const bool temporal = argc == 2 && std::string_view(argv[1]) == "--temporal";
    if (argc != 1 && !temporal) return 2;
    @autoreleasepool {
        // Drive the current process's own GLFW window. AppKit's timers also run
        // inside glfwWaitEventsTimeout while the drawable is miniaturized.
        __block int stage = 0;
        __block NSWindow* focusSink = nil;
        __block bool focusObserved = false;
        NSTimer* timer = [NSTimer scheduledTimerWithTimeInterval:0.45 repeats:YES block:^(NSTimer* sender) {
            for (NSWindow* window in NSApp.windows) {
                if (![window.title hasPrefix:@"PBR-RenderLab "]) continue;
                if (temporal) {
                    switch (stage) {
                    case 0:
                        [window makeKeyAndOrderFront:nil];
                        [window setContentSize:NSMakeSize(392, 644)];
                        break;
                    case 1:
                        [window miniaturize:nil];
                        break;
                    case 2:
                        if (!window.miniaturized) return;
                        [window deminiaturize:nil];
                        break;
                    case 3:
                        if (window.miniaturized) return;
                        [window setContentSize:NSMakeSize(860, 512)];
                        [window makeKeyAndOrderFront:nil];
                        break;
                    case 4:
                        focusSink = [[NSWindow alloc] initWithContentRect:NSMakeRect(40,40,64,64)
                            styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
                        focusSink.title = @"Temporal focus test";
                        focusSink.releasedWhenClosed = NO;
                        [focusSink makeKeyAndOrderFront:nil];
                        break;
                    case 5:
                        focusObserved = focusSink.keyWindow && !window.keyWindow;
                        std::cout << "probe own-window focus transfer=" << (focusObserved ? "observed" : "missed") << std::endl;
                        [window makeKeyAndOrderFront:nil];
                        [focusSink close];
                        focusSink = nil;
                        break;
                    case 6:
                        moveTo(window, 100, 70); // Main diagnostics panel at (12,12).
                        break;
                    case 7:
                        std::cout << "probe wheel over panel" << std::endl;
                        wheel(window);
                        break;
                    case 8:
                        moveTo(window, 850, 501); // Scene viewport below/right of both panels.
                        break;
                    case 9:
                        std::cout << "probe wheel over scene" << std::endl;
                        wheel(window);
                        break;
                    case 10:
                        std::cout << "probe sent Space freeze" << std::endl;
                        sendKey(window, 49, @" ");
                        break;
                    case 11:
                        std::cout << "probe sent N step" << std::endl;
                        sendKey(window, 45, @"n");
                        break;
                    case 12:
                        std::cout << "probe sent Space resume" << std::endl;
                        sendKey(window, 49, @" ");
                        break;
                    case 13:
                        std::cout << "probe sent Escape" << std::endl;
                        sendKey(window, 53, @"\x1b");
                        break;
                    default:
                        // If Escape was lost, release our test window and report failure.
                        [sender invalidate];
                        [window performClose:nil];
                        break;
                    }
                    ++stage;
                    break;
                }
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
        options.scene = temporal ? renderlab::Scene::Temporal : renderlab::Scene::Pbr;
        if (temporal) {
            options.aa = renderlab::AaMode::Taa;
            options.traceTemporal = true;
        }
        try { renderlab::runRenderer(renderlab::assetsDirectory({}), options); }
        catch (const std::exception& e) {
            [timer invalidate];
            std::cerr << e.what() << '\n';
            return 1;
        }
        [timer invalidate];
        if (temporal) {
            if (stage != 14 || !focusObserved) return 1;
            std::cout << "macOS temporal resize focus and Escape PASS" << std::endl;
            return 0;
        }
        if (stage != 5) return 1;
        std::cout << "macOS HDR resize, miniaturize, restore and close PASS\n";
        return 0;
    }
}
