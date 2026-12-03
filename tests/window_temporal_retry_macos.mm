#include "renderer.hpp"
#include "temporal_allocation_fault.hpp"

#import <Cocoa/Cocoa.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <iostream>
#include <optional>
#include <string_view>
#include <vector>

namespace {
using renderlab::testing::BadReasonAllocation;
constexpr int width = 640, height = 400;
struct Sample {
    int attempts{}, meshes{}, fbo{}, accepted{}, first{}, historyValid = -1;
    bool retained{}, diagnostics{}, failedNamesReleased{};
    std::vector<unsigned char> pixels;
};

struct Probe {
    static inline Probe* active{};
    PFNGLDRAWELEMENTSPROC realElements{};
    PFNGLDRAWARRAYSPROC realArrays{};
    std::optional<BadReasonAllocation> fault;
    int index{};
    std::array<Sample, 23> samples;
    GLuint originalFbo{};

    // Observe the production scene attachment and completed resolve on the driver.
    static void GLAD_API_PTR elements(GLenum mode, GLsizei count, GLenum type, const void* indices) {
        auto& p = *active;
        if (p.index < int(p.samples.size())) {
            GLint program{};
            glGetIntegerv(GL_CURRENT_PROGRAM, &program);
            if (glGetUniformLocation(program, "uViewProjection") >= 0) {
                auto& s = p.samples[p.index];
                if (++s.meshes == 1) glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &s.fbo);
                if (!p.originalFbo) p.originalFbo = s.fbo;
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
        const auto location = glGetUniformLocation(program, "uHistoryValid");
        if (location < 0) return;
        auto& sample = p.samples[p.index];
        glGetUniformiv(program, location, &sample.historyValid);
        glReadBuffer(GL_COLOR_ATTACHMENT1);
        std::vector<unsigned char> reasons(width * height);
        glReadPixels(0, 0, width, height, GL_RED, GL_UNSIGNED_BYTE, reasons.data());
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        sample.accepted = int(std::count(reasons.begin(), reasons.end(), 0));
        sample.first = int(std::count(reasons.begin(), reasons.end(), 1));
    }
    void before() {
        if (index == 2) fault.emplace();
        if (index == 16) fault.reset();
        // Off -> failed TAA -> Off -> failed TAA -> Off -> successful identical TAA.
        if (index == 2 || index == 7 || index == 10 || index == 15 || index == 18) {
            ImGui::ActivateItemByID(ImGui::FindWindowByName("Temporal")->GetID("Antialiasing"));
        } else if (index == 3 || index == 8 || index == 11 || index == 16 || index == 19) {
            auto* popup = ImGui::FindWindowByName("##Combo_00");
            if (!popup) return;
            const bool off = index == 8 || index == 16;
            ImGui::ActivateItemByID(ImHashStr(off ? "Off" : "TAA", 0, popup->GetID(off ? 0 : 2)));
        }
    }
    void after(ImGuiContext& ctx) {
        auto& s = samples[index];
        s.attempts = BadReasonAllocation::attempts;
        const std::string_view text = ctx.LogBuffer.c_str();
        s.diagnostics = text.find("Requested: 640 x 400 RGBA32F (TAA history)") != text.npos &&
                        text.find("Retained: 640 x 400 RGBA32F (HDR only)") != text.npos;
        s.failedNamesReleased = BadReasonAllocation::texture && !glIsTexture(BadReasonAllocation::texture) &&
                                BadReasonAllocation::fbo && !glIsFramebuffer(BadReasonAllocation::fbo);
        if (originalFbo && glIsFramebuffer(originalFbo)) {
            glBindFramebuffer(GL_READ_FRAMEBUFFER, originalFbo);
            s.retained = glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        }
        glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
        glReadBuffer(GL_BACK);
        s.pixels.resize(width * height * 4);
        glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, s.pixels.data());
        std::cout << "retry frame=" << index << " injected-attempts=" << s.attempts << " meshes=" << s.meshes
                  << " scene-fbo=" << s.fbo << " retained-fbo-complete=" << s.retained
                  << " failed-names-released=" << s.failedNamesReleased << " requested-retained-labels=" << s.diagnostics
                  << " history-valid=" << s.historyValid << " first=" << s.first << " accepted=" << s.accepted << '\n';
        ++index;
    }
    void verify() const {
        if (index != int(samples.size()) || !originalFbo) throw std::runtime_error("Incomplete allocation sequence");
        for (int i : {3,4,5,6,7,11,12,13,14,15}) {
            const auto& s = samples[i];
            if (s.attempts != (i < 11 ? 1 : 2))
                throw std::runtime_error("Incorrect failed allocation count on held/reselected TAA");
            if (s.meshes || !s.retained || !s.failedNamesReleased || !s.diagnostics ||
                s.pixels != samples[i < 11 ? 2 : 10].pixels)
                throw std::runtime_error("Failed request lost retained image, storage or diagnostics");
        }
        for (int i : {2,8,9,10,16,17,18}) {
            const auto& s = samples[i];
            if (s.meshes != 24 || s.fbo != int(originalFbo) || !s.retained ||
                (i && s.pixels == samples[i-1].pixels))
                throw std::runtime_error("Off did not draw and present a new scene with the original framebuffer");
        }
        const auto& recovered = samples[19];
        if (recovered.meshes != 24 || recovered.fbo == int(originalFbo) || recovered.retained ||
            recovered.historyValid != 0 || recovered.first != width*height)
            throw std::runtime_error("Reselected TAA did not allocate and reset every history pixel");
        const auto& next = samples[20];
        if (next.fbo != recovered.fbo || next.historyValid != 1 || next.accepted < 1000)
            throw std::runtime_error("TAA history did not rebuild on the next draw");
    }
};

void before(ImGuiContext*, ImGuiContextHook*) { Probe::active->before(); }
void startLog(ImGuiContext*, ImGuiContextHook*) { ImGui::LogToBuffer(0); }
void after(ImGuiContext* ctx, ImGuiContextHook*) {
    if (Probe::active->index < int(Probe::active->samples.size())) Probe::active->after(*ctx);
    ImGui::LogFinish();
}
} // namespace

int main() {
    @autoreleasepool {
        Probe probe;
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
                [window makeKeyAndOrderFront:nil];
                p.realArrays = glDrawArrays;
                p.realElements = glDrawElements;
                glDrawArrays = Probe::arrays;
                glDrawElements = Probe::elements;
                ImGuiContextHook hook;
                hook.Type = ImGuiContextHookType_NewFramePre; hook.Callback = before;
                ImGui::AddContextHook(ctx, &hook);
                hook.Type = ImGuiContextHookType_NewFramePost; hook.Callback = startLog;
                ImGui::AddContextHook(ctx, &hook);
                hook.Type = ImGuiContextHookType_EndFramePre; hook.Callback = after;
                ImGui::AddContextHook(ctx, &hook);
                return;
            }
        }];
        renderlab::Options opts;
        opts.scene = renderlab::Scene::Temporal;
        opts.pixelWidth = width; opts.pixelHeight = height;
        opts.traceTemporal = true;
        int status = 0;
        try {
            renderlab::runRenderer(renderlab::assetsDirectory({}), opts);
            probe.verify();
            std::cout << "macOS temporal allocation retry PASS\n";
        } catch (const std::exception& error) {
            std::cerr << error.what() << '\n';
            status = 1;
        }
        [timer invalidate];
        if (probe.realArrays) glDrawArrays = probe.realArrays;
        if (probe.realElements) glDrawElements = probe.realElements;
        return status;
    }
}
