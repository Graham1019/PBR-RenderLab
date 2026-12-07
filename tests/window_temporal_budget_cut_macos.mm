#include "renderer.hpp"

#import <Cocoa/Cocoa.h>
#include <glad/gl.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iostream>
#include <numbers>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
constexpr int width = 1280, height = 800;
constexpr int lastWarm = 5;
struct Sample {
    int fbo{}, valid = -1, phase{}, w{}, h{};
    std::array<int,6> histogram{}; // R8 codes 0..4 and unrecognized values
    std::array<float,4> jitter{};
    std::array<float,16> vp{};
    bool failure{};
    std::vector<unsigned char> reasons;
};

// Read the camera from the material draw and the R8 reason codes and jitter
// uniform from the completed resolve, before the renderer rotates its history.
struct Probe {
    static inline Probe* active{};
    NSWindow* window{};
    PFNGLDRAWELEMENTSPROC realElements{};
    PFNGLDRAWARRAYSPROC realArrays{};
    std::string_view scenario;
    int recovered{}, index{};
    std::vector<Sample> samples;
    Probe(std::string_view id) : scenario(id), recovered(id == "B03" ? 22 : 15), samples(recovered + 4) {}

    static void GLAD_API_PTR elements(GLenum mode, GLsizei count, GLenum type, const void* indices) {
        auto& p = *active;
        if (p.index < int(p.samples.size()) && !p.samples[p.index].fbo) {
            GLint program{};
            glGetIntegerv(GL_CURRENT_PROGRAM, &program);
            const auto vp = glGetUniformLocation(program, "uViewProjection");
            if (vp >= 0) {
                auto& s = p.samples[p.index];
                glGetUniformfv(program, vp, s.vp.data());
                glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &s.fbo);
            }
        }
        p.realElements(mode, count, type, indices);
    }
    static void GLAD_API_PTR arrays(GLenum mode, GLint first, GLsizei count) {
        auto& p = *active;
        p.realArrays(mode, first, count);
        if (p.index >= int(p.samples.size())) return;
        GLint program{};
        glGetIntegerv(GL_CURRENT_PROGRAM, &program);
        const auto valid = glGetUniformLocation(program, "uHistoryValid");
        if (valid < 0) return;
        auto& s = p.samples[p.index];
        GLint viewport[4], readBuffer, pack;
        glGetIntegerv(GL_VIEWPORT, viewport);
        s.w = viewport[2]; s.h = viewport[3];
        glGetUniformiv(program, valid, &s.valid);
        glGetUniformfv(program, glGetUniformLocation(program, "uJitter"), s.jitter.data());
        constexpr std::array<float,8> x{0, -.25f, .25f, -.375f, .125f, -.125f, .375f, -.4375f};
        constexpr std::array<float,8> y{-1.f/6, 1.f/6, -7.f/18, -1.f/18, 5.f/18, -5.f/18, 1.f/18, 7.f/18};
        for (int k = 0; k < 8; ++k)
            if (std::abs(s.jitter[0]*s.w-x[k]) < 1.e-5f && std::abs(s.jitter[1]*s.h-y[k]) < 1.e-5f)
                s.phase = k + 1;

        glGetIntegerv(GL_READ_BUFFER, &readBuffer);
        glGetIntegerv(GL_PACK_ALIGNMENT, &pack);
        glReadBuffer(GL_COLOR_ATTACHMENT1);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        std::vector<unsigned char> reasons(s.w * s.h);
        glReadPixels(0, 0, s.w, s.h, GL_RED, GL_UNSIGNED_BYTE, reasons.data());
        glPixelStorei(GL_PACK_ALIGNMENT, pack);
        glReadBuffer(static_cast<GLenum>(readBuffer));
        for (auto code : reasons) ++s.histogram[std::min<int>(code, 5)];
        if (p.index == lastWarm || p.index == p.recovered || p.index == p.recovered + 1)
            s.reasons = std::move(reasons);
    }
    void before() const {
        // drawFrames obtains framebuffer dimensions before starting ImGui's frame.
        // A resize here first affects the next draw; a button input affects this draw.
        const CGFloat scale = window.backingScaleFactor;
        if (index == 0 || index == recovered - 1)
            [window setContentSize:NSMakeSize(width / scale, height / scale)];
        if (index == lastWarm)
            [window setContentSize:NSMakeSize(2 * width / scale, 2 * height / scale)];
        if ((scenario == "B01" && index == 10) || (scenario == "B02" && index == recovered) ||
            (scenario == "B03" && index == 7) || (scenario == "B04" && (index == 8 || index == 11))) {
            if (auto* panel = ImGui::FindWindowByName("Temporal"))
                ImGui::ActivateItemByID(panel->GetID("Camera cut"));
            std::cout << "Camera cut input frame=" << index << '\n';
        }
    }
    void after(const ImGuiContext& ctx) {
        if (index >= int(samples.size())) return;
        auto& s = samples[index];
        const std::string_view log(ctx.LogBuffer.c_str());
        s.failure = log.find("Requested: 2560 x 1600 RGBA32F (TAA history)") != log.npos &&
                    log.find("Retained: 1280 x 800 RGBA32F (TAA history)") != log.npos &&
                    log.find("256 MiB attachment budget") != log.npos;
        std::cout << "frame=" << index << " budget-panel=" << s.failure << " scene-fbo=" << s.fbo
                  << " viewport=" << s.w << 'x' << s.h << " history-valid=" << s.valid
                  << " reason-accepted=" << s.histogram[0] << " reason-first=" << s.histogram[1]
                  << " sky=" << s.histogram[2] << " invalid=" << s.histogram[3] << " depth=" << s.histogram[4]
                  << " unknown=" << s.histogram[5] << " jitter-uv=" << s.jitter[0] << ',' << s.jitter[1]
                  << ',' << s.jitter[2] << ',' << s.jitter[3]
                  << " phase=" << s.phase << "/8 vp00=" << s.vp[0] << " vp20=" << s.vp[8] << '\n';
        ++index;
    }
    void verify(const std::filesystem::path& directory) const {
        std::filesystem::create_directories(directory);
        // P5 payloads retain glReadPixels row order (bottom row first) and
        // original 0..4 reason bytes. Preserve these on assertion failure too.
        for (int i : {lastWarm, recovered, recovered + 1}) {
            const auto& s = samples[i];
            if (s.reasons.empty()) continue;
            std::ofstream file(directory / ("frame-" + std::to_string(i) + ".pgm"), std::ios::binary);
            file << "P5\n" << s.w << ' ' << s.h << "\n255\n";
            file.write(reinterpret_cast<const char*>(s.reasons.data()), s.reasons.size());
            file.close();
            if (!file) throw std::runtime_error("Cannot save raw R8 reason readback");
        }
        std::cout << "readback-format=R8 failed-frames=" << std::count_if(samples.begin(), samples.end(),
            [](const Sample& s) { return s.failure; }) << '\n';
        if (index != int(samples.size())) throw std::runtime_error("Incomplete native window sequence");
        const auto& warm = samples[lastWarm];
        if (!warm.fbo || warm.w != width || warm.h != height || warm.valid != 1 ||
            warm.phase != 5 || warm.histogram[0] == 0 || warm.histogram[1] != 0)
            throw std::runtime_error("Expected five accumulated warm frames at the retained size");
        for (int i = lastWarm + 1; i < recovered; ++i) {
            const auto& s = samples[i];
            if (!s.failure || s.fbo || s.valid != -1)
                throw std::runtime_error("Expected the budget panel and no scene or resolve during failure");
        }
        const int cuts = scenario == "B05" ? 0 : scenario == "B04" ? 2 : 1;
        const auto& restored = samples[recovered];
        // The horizontal view-projection row directly measures the yaw applied
        // by the real buttons, including both 47-degree cuts in B04.
        const auto yaw = [](const Sample& s) { return std::atan2(-s.vp[8], s.vp[0]); };
        const double delta = std::remainder(yaw(restored) - yaw(warm), 2 * std::numbers::pi);
        if (std::abs(delta - cuts * 47.0 * std::numbers::pi / 180.0) > .0001)
            throw std::runtime_error("Recovered camera did not receive the requested number of cuts");
        for (int i = recovered; i < int(samples.size()); ++i) {
            const auto& s = samples[i];
            const bool reset = cuts && i == recovered;
            const int expectedPhase = ((cuts ? 0 : warm.phase) + i - recovered) % 8 + 1;
            if (s.failure || s.fbo != warm.fbo || s.w != width || s.h != height || s.histogram[5])
                throw std::runtime_error("Expected recovery with the original complete scene framebuffer");
            if (reset && (s.valid != 0 || s.histogram[1] != width * height || s.histogram[0] != 0))
                throw std::runtime_error("First post-cut draw reused pre-cut history");
            if (!reset && (s.valid != 1 || s.histogram[1] != 0 || s.histogram[0] == 0))
                throw std::runtime_error("Expected normal history accumulation");
            if (s.phase != expectedPhase) throw std::runtime_error("Unexpected resolved jitter phase");
        }
    }
};
} // namespace

int main(int argc, char** argv) {
    constexpr std::array<std::string_view,5> scenarios{"B01", "B02", "B03", "B04", "B05"};
    if (argc != 3 || std::find(scenarios.begin(), scenarios.end(), argv[1]) == scenarios.end()) {
        std::cerr << "usage: renderlab_window_temporal_budget_cut B01|B02|B03|B04|B05 readback-directory\n";
        return 2;
    }
    @autoreleasepool {
        Probe probe(argv[1]);
        Probe::active = &probe;
        const double deadline = NSProcessInfo.processInfo.systemUptime + 30;
        NSTimer* timer = [NSTimer scheduledTimerWithTimeInterval:.02 repeats:YES block:^(NSTimer*) {
            for (NSWindow* window in NSApp.windows) {
                if (![window.title hasPrefix:@"PBR-RenderLab "]) continue;
                auto& p = *Probe::active;
                if (p.index == int(p.samples.size()) || NSProcessInfo.processInfo.systemUptime > deadline) {
                    [window performClose:nil]; return;
                }
                auto* ctx = ImGui::GetCurrentContext();
                if (!ctx || p.realArrays) return;
                p.window = window;
                [window makeKeyAndOrderFront:nil];
                p.realArrays = glDrawArrays; p.realElements = glDrawElements;
                glDrawArrays = Probe::arrays; glDrawElements = Probe::elements;
                ImGuiContextHook hook;
                hook.Type = ImGuiContextHookType_NewFramePre;
                hook.Callback = [](ImGuiContext*, ImGuiContextHook*) { Probe::active->before(); };
                ImGui::AddContextHook(ctx, &hook);
                hook.Type = ImGuiContextHookType_NewFramePost;
                hook.Callback = [](ImGuiContext*, ImGuiContextHook*) { ImGui::LogToBuffer(0); };
                ImGui::AddContextHook(ctx, &hook);
                hook.Type = ImGuiContextHookType_EndFramePre;
                hook.Callback = [](ImGuiContext* c, ImGuiContextHook*) { Probe::active->after(*c); ImGui::LogFinish(); };
                ImGui::AddContextHook(ctx, &hook);
                return;
            }
        }];
        renderlab::Options opts;
        opts.scene = renderlab::Scene::Temporal;
        opts.aa = renderlab::AaMode::Taa;
        opts.still = true;
        opts.traceTemporal = true;
        int status = 0;
        try {
            renderlab::runRenderer(renderlab::assetsDirectory({}), opts);
            probe.verify(argv[2]);
            std::cout << probe.scenario << " budget recovery and subsequent accumulation PASS\n";
        } catch (const std::exception& e) {
            std::cerr << e.what() << '\n'; status = 1;
        }
        [timer invalidate];
        if (probe.realArrays) glDrawArrays = probe.realArrays;
        if (probe.realElements) glDrawElements = probe.realElements;
        return status;
    }
}
