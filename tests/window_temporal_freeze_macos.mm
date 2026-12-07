#include "renderer.hpp"

#import <Cocoa/Cocoa.h>
#include <glad/gl.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <string_view>
#include <vector>

namespace {
constexpr int width = 960, height = 600;
struct Sample {
    int meshes{}, changed{}, temporal{};
    std::array<float, 3> ndc{};
    std::array<float, 16> viewProjection{};
    std::string panel;
};
struct Probe {
    int index{};
    std::array<Sample, 29> samples{};
    std::vector<unsigned char> previous;
    PFNGLDRAWELEMENTSPROC realDraw{};
    static inline Probe* active{};
    static void GLAD_API_PTR draw(GLenum mode, GLsizei count, GLenum type, const void* indices) {
        auto& self = *active;
        if (self.index < int(self.samples.size())) {
            GLint program{};
            glGetIntegerv(GL_CURRENT_PROGRAM, &program);
            const auto jitter = glGetUniformLocation(program, "uJitterNdc");
            if (jitter >= 0) {
                auto& sample = self.samples[self.index];
                if (++sample.meshes == 1) {
                    glGetUniformiv(program, glGetUniformLocation(program, "uTemporal"), &sample.temporal);
                    glGetUniformfv(program, jitter, sample.ndc.data());
                    glGetUniformfv(program, glGetUniformLocation(program, "uViewProjection"), sample.viewProjection.data());
                }
            }
        }
        self.realDraw(mode, count, type, indices);
    }
    void before(ImGuiContext& ctx) const {
        // Input events go only to this GLFW window's ImGui context.
        auto& io = ctx.IO;
        io.AddMousePosEvent(index >= 7 ? 810 : index == 6 ? 830 : 870, index >= 6 ? 500 : 520);
        if (index == 3 || index == 16) io.AddKeyEvent(ImGuiKey_Space, true);
        if (index == 4 || index == 17) io.AddKeyEvent(ImGuiKey_Space, false);
        if (index == 5 || index == 8) io.AddMouseButtonEvent(ImGuiMouseButton_Right, index == 5);
        if (index == 9 || index == 10 || index == 14 || index == 15)
            io.AddKeyEvent(ImGuiKey_N, index == 9 || index == 14);
        if (index == 19 || index == 22 || index == 25)
            ImGui::ActivateItemByID(ImGui::FindWindowByName("Temporal")->GetID("Antialiasing"));
        if (index == 20 || index == 23 || index == 26) {
            auto* popup = ImGui::FindWindowByName("##Combo_00");
            if (popup) {
                const int item = (index - 20) / 3;
                constexpr std::array names{"Off", "Jitter only", "TAA"};
                ImGui::ActivateItemByID(ImHashStr(names[item], 0, popup->GetID(item)));
            }
        }
        if (index == 12) ImGui::ActivateItemByID(ImGui::FindWindowByName("Temporal")->GetID("Camera cut"));
    }
    void after(ImGuiContext& ctx) {
        auto& sample = samples[index];
        const std::string_view text = ctx.LogBuffer.c_str();
        const auto frames = text.find(" frames,");
        const auto start = frames == text.npos ? text.npos : text.rfind("History ", frames);
        if (start != text.npos)
            sample.panel = text.substr(start, text.find_first_of("\r\n", start) - start);
        // EndFramePre is after scene presentation and before the ImGui overlay draw.
        glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
        glReadBuffer(GL_BACK);
        std::vector<unsigned char> pixels(width * height * 4);
        glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        if (!previous.empty()) {
            for (std::size_t p = 0; p < pixels.size(); p += 4)
                if (!std::equal(pixels.begin()+p, pixels.begin()+p+3, previous.begin()+p)) ++sample.changed;
        }
        previous.swap(pixels);
        std::cout << "freeze frame=" << index << " meshes=" << sample.meshes << " changed-pixels=" << sample.changed
                  << " temporal=" << sample.temporal << " jitter-uniform-px=(" << sample.ndc[0]*width/2 << ',' << sample.ndc[1]*height/2
                  << ") panel=" << sample.panel << '\n';
        ++index;
    }
    void verify(bool lit) const {
        if (index != int(samples.size())) throw std::runtime_error("Freeze input sequence incomplete");
        for (auto i : {3,4,5,6,7,8,10,11,13,15})
            if (samples[i].changed || samples[i].meshes) throw std::runtime_error("Scene redrawn or pixels changed on hold");
        for (auto i : {2,9,12,14,16,17,18})
            if (samples[i].meshes != 24 || !samples[i].changed) throw std::runtime_error("Step, cut or resume missed a scene draw");
        if (samples[2].viewProjection == samples[9].viewProjection)
            throw std::runtime_error("Right drag did not change the camera used for the next step");
        if (!lit && samples[12].panel.find("phase: none") == std::string::npos)
            throw std::runtime_error("Non-jittered material view reported a phase");
        const auto checkJitter = [&](int i, float x, float y) {
            const auto& ndc = samples[i].ndc;
            if (!samples[i].temporal || std::abs(ndc[0]*width/2-x) > 1.e-5f || std::abs(ndc[1]*height/2-y) > 1.e-5f)
                throw std::runtime_error("GPU material jitter differs from panel phase");
        };
        if (lit) {
            for (auto i : {12,13,14,15}) {
                const std::string expected = i <= 13 ? "phase 1/8" : "phase 2/8";
                if (samples[i].panel.find(expected) == std::string::npos)
                    throw std::runtime_error("Unexpected rendered ImGui text: " + samples[i].panel);
            }
            checkJitter(12, 0.f, -1.f/6);
            checkJitter(14, -.25f, 1.f/6);
        }
        if (samples[20].temporal || samples[20].panel.find("History 0 frames, last rendered phase: none") == std::string::npos ||
            samples[23].panel.find("History 0 frames, last rendered phase 1/8") == std::string::npos ||
            samples[26].panel.find("History 1 frames, last rendered phase 1/8") == std::string::npos)
            throw std::runtime_error("Off / jitter only / TAA panel state did not follow the draw");
        for (auto i : {23,26}) checkJitter(i, 0, -1.f/6);
        for (auto i : {24,27}) checkJitter(i, -.25f, 1.f/6);
    }
};

void before(ImGuiContext* ctx, ImGuiContextHook*) { Probe::active->before(*ctx); }
void startLog(ImGuiContext*, ImGuiContextHook*) { ImGui::LogToBuffer(0); }
void after(ImGuiContext* ctx, ImGuiContextHook*) {
    if (Probe::active->index < int(Probe::active->samples.size())) Probe::active->after(*ctx);
    ImGui::LogFinish();
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    @autoreleasepool {
        Probe probe;
        Probe::active = &probe;
        NSTimer* timer = [NSTimer scheduledTimerWithTimeInterval:.02 repeats:YES block:^(NSTimer*) {
            for (NSWindow* window in NSApp.windows) {
                if (![window.title hasPrefix:@"PBR-RenderLab "]) continue;
                auto& driver = *Probe::active;
                if (driver.index == int(driver.samples.size())) { [window performClose:nil]; return; }
                auto* ctx = ImGui::GetCurrentContext();
                if (!ctx || driver.realDraw) return;
                [window makeKeyAndOrderFront:nil];
                ctx->IO.ConfigInputTrickleEventQueue = false;
                driver.realDraw = glDrawElements;
                glDrawElements = Probe::draw;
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
        opts.view = argv[1];
        opts.aa = renderlab::AaMode::Taa;
        opts.pixelWidth = width; opts.pixelHeight = height;
        opts.traceTemporal = true; opts.runFrames = 180;
        try {
            renderlab::runRenderer(renderlab::assetsDirectory({}), opts);
            [timer invalidate];
            if (probe.realDraw) glDrawElements = probe.realDraw;
            probe.verify(*opts.view == "lit");
            std::cout << "macOS freeze pixels " << *opts.view << " PASS\n";
            return 0;
        } catch (const std::exception& e) {
            [timer invalidate];
            if (probe.realDraw) glDrawElements = probe.realDraw;
            std::cerr << e.what() << '\n';
            return 1;
        }
    }
}
