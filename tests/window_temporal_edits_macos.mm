#include "renderer.hpp"

#import <Cocoa/Cocoa.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <array>
#include <cmath>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

// The pinned ImGui version exposes per-context frame hooks. Supply real pointer
// events AFTER the GLFW backend updates the queue. No global pointer or HID events.
struct Action { const char* label; bool popup = false; };
constexpr std::array actions{
    Action{"Exposure (EV)"}, Action{"Clamp instead of Reinhard"}, Action{"Enable normal map"},
    Action{"Environment lighting"}, Action{"Diffuse IBL"}, Action{"Model"}, Action{"diagnostic.gltf", true}
};

struct Driver {
    enum Phase { Find, Press, Release, Settle } phase = Find;
    std::size_t action = 0;
    int row = 0, settle = 0;
    ImVec2 point{};
    ImGuiID target{};
    bool installed = false, closed = false;
    std::string error;

    bool done() const { return action == actions.size() || !error.empty(); }
    void before(ImGuiContext& ctx) {
        if (done()) return;
        const auto& step = actions[action];
        auto* window = ImGui::FindWindowByName(step.popup ? "##Combo_00" : "PBR-RenderLab");
        if (phase == Find && (!window || !window->WasActive)) {
            if (++settle > 60) error = std::string("Missing panel for ") + step.label;
            return;
        }
        auto& io = ctx.IO;
        if (phase == Find) {
            target = ImHashStr(step.label, 0, window->ID);
            // Search a column through the live panel. HoveredId below confirms the
            // requested widget at the actual tested position before either click edge.
            point = {window->InnerClipRect.Min.x + 32.f,
                     window->InnerClipRect.Min.y + 3.f + 6.f * row};
            if (point.y >= window->InnerClipRect.Max.y) {
                error = std::string("Widget absent from visible panel: ") + step.label;
                return;
            }
            io.AddMousePosEvent(point.x, point.y);
        } else {
            io.AddMousePosEvent(point.x, point.y);
            if (phase == Press) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
            if (phase == Release) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        }
    }
    void after(const ImGuiContext& ctx) {
        if (done()) return;
        const auto& step = actions[action];
        if (phase == Find) {
            if (!target) return;
            if (ctx.HoveredId != target) {
                ++row;
                return;
            }
            std::cout << "probe click " << step.label << " at " << point.x << ',' << point.y << '\n';
            phase = Press;
        } else if (phase == Press) {
            phase = Release;
        } else if (phase == Release) {
            phase = Settle;
            settle = 0;
        } else if (++settle == 5) {
            std::cout << "probe settled " << step.label << '\n';
            ++action;
            phase = Find;
            row = settle = 0;
            target = 0;
        }
    }
};

void beforeFrame(ImGuiContext* ctx, ImGuiContextHook* hook) {
    static_cast<Driver*>(hook->UserData)->before(*ctx);
}
void afterFrame(ImGuiContext* ctx, ImGuiContextHook* hook) {
    static_cast<Driver*>(hook->UserData)->after(*ctx);
}

double field(const std::string& line, const char* key) {
    const auto pos = line.find(key);
    if (pos == std::string::npos) throw std::runtime_error(std::string("Missing trace field ") + key);
    return std::stod(line.substr(pos + std::char_traits<char>::length(key)));
}

void verify(const std::string& log) {
    std::istringstream lines(log);
    std::string line, prior, marker;
    std::vector<std::string> frames;
    std::size_t action = 0;
    while (std::getline(lines, line)) {
        if (line.starts_with("probe click ")) {
            marker = actions.at(action).label;
            frames = {prior};
        } else if (line.starts_with("temporal event=draw ")) {
            prior = line;
            if (!marker.empty()) frames.push_back(line);
        } else if (line.starts_with("probe settled ")) {
            if (line != "probe settled " + marker || frames.size() < 4 || frames.front().empty())
                throw std::runtime_error("Incomplete observation for " + marker);
            const bool display = action <= 1;
            const bool changesShading = action == 2 || action == 4 || action == 6;
            bool reset = false;
            int lastAge = static_cast<int>(field(frames.front(), " age="));
            for (std::size_t i = 1; i < frames.size(); ++i) {
                int age = static_cast<int>(field(frames[i], " age="));
                if (display && age != lastAge + 1) throw std::runtime_error(marker + " reset history");
                reset |= age == 1;
                lastAge = age;
            }
            if (changesShading && (!reset || lastAge < 2)) throw std::runtime_error(marker + " missed history reset/recovery");
            const char* key = action == 0 ? " ev=" : action == 1 ? " clamp=" :
                action == 2 ? " normalMap=" : action == 4 ? " iblDiffuse=" : action == 6 ? " vertices=" : nullptr;
            if (key && field(frames.front(), key) == field(frames.back(), key))
                throw std::runtime_error(marker + " did not change " + key);
            if ((action == 2 || action == 6) && field(frames.front(), " revision=") >= field(frames.back(), " revision="))
                throw std::runtime_error(marker + " did not advance the scene revision");
            if (key) std::cout << "verified " << marker << key << field(frames.front(),key) << " -> "
                               << field(frames.back(),key) << " reset=" << reset << '\n';
            ++action;
            marker.clear();
        }
    }
    if (action != actions.size()) throw std::runtime_error("Interaction sequence did not complete");
}
} // namespace

int main() {
    @autoreleasepool {
        Driver driver;
        Driver* probe = &driver;
        NSTimer* timer = [NSTimer scheduledTimerWithTimeInterval:.04 repeats:YES block:^(NSTimer*) {
            for (NSWindow* window in NSApp.windows) {
                if (![window.title hasPrefix:@"PBR-RenderLab "]) continue;
                if (probe->done()) {
                    if (!probe->closed) {
                        probe->closed = true;
                        [window performClose:nil];
                    }
                    return;
                }
                auto* ctx = ImGui::GetCurrentContext();
                if (!ctx || probe->installed) return;
                [window makeKeyAndOrderFront:nil];
                ctx->IO.ConfigInputTrickleEventQueue = false;
                ImGuiContextHook hook;
                hook.Type = ImGuiContextHookType_NewFramePre;
                hook.Callback = beforeFrame;
                hook.UserData = probe;
                ImGui::AddContextHook(ctx, &hook);
                hook.Type = ImGuiContextHookType_EndFramePre;
                hook.Callback = afterFrame;
                ImGui::AddContextHook(ctx, &hook);
                probe->installed = true;
                return;
            }
        }];
        renderlab::Options opts;
        opts.scene = renderlab::Scene::Assets;
        opts.view = "lit";
        opts.aa = renderlab::AaMode::Taa;
        opts.ibl = true;
        opts.traceTemporal = true;
        opts.pixelWidth = 960;
        opts.pixelHeight = 720;
        opts.runFrames = 900;
        std::ostringstream trace;
        auto* original = std::cout.rdbuf(trace.rdbuf());
        try {
            renderlab::runRenderer(renderlab::assetsDirectory({}), opts);
        } catch (const std::exception& e) {
            driver.error = e.what();
        }
        [timer invalidate];
        std::cout.rdbuf(original);
        std::cout << trace.str();
        try {
            if (!driver.error.empty()) throw std::runtime_error(driver.error);
            verify(trace.str());
            std::cout << "macOS temporal panel edits PASS\n";
            return 0;
        } catch (const std::exception& e) {
            std::cerr << "Temporal edit probe failed: " << e.what() << '\n';
            return 1;
        }
    }
}
