#include "renderer.hpp"
#include "temporal_frame.hpp"
#include "temporal_resolver.hpp"
#include "temporal_capture.hpp"
#include "temporal_smoke.hpp"
#include "asset_scene.hpp"
#include "asset_smoke.hpp"
#include "demo_scene.hpp"
#include "geometry_smoke.hpp"
#include "hdr.hpp"
#include "hdr_smoke.hpp"
#include "environment.hpp"
#include "ibl_lighting.hpp"
#include "ibl_smoke.hpp"
#include "pbr_scene.hpp"
#include "pbr_smoke.hpp"
#include "path_text.hpp"
#include "triangle.hpp"
#include "shadow.hpp"
#include "shadow_smoke.hpp"
#include "benchmark.hpp"
#include "memory_smoke.hpp"
#include "source_version.hpp"

#include <GLFW/glfw3.h>
#include <imgui.h>
#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_opengl3.h>

#include <array>
#include <algorithm>
#include <fstream>
#include <vector>
#include <tuple>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>

namespace renderlab {
namespace {

using Clock = std::chrono::steady_clock;
constexpr std::array<float, 3> clearColor{0.035f, 0.047f, 0.075f};

class GlfwSession {
public:
    GlfwSession() {
        glfwSetErrorCallback([](int code, const char* message) {
            std::cerr << "GLFW " << code << ": " << message << '\n';
        });
        if (!glfwInit()) throw std::runtime_error("GLFW initialization failed");
    }
    ~GlfwSession() { glfwTerminate(); }
    GlfwSession(const GlfwSession&) = delete;
    GlfwSession& operator=(const GlfwSession&) = delete;
};

void checkGl(const char* step) {
    std::ostringstream errors;
    for (GLenum error = glGetError(); error != GL_NO_ERROR; error = glGetError()) {
        errors << " 0x" << std::hex << error;
    }
    if (!errors.str().empty()) throw std::runtime_error(std::string(step) + ": GL error" + errors.str());
}

void GLAD_API_PTR debugMessage(GLenum, GLenum type, GLuint id, GLenum severity,
                               GLsizei, const GLchar* message, const void*) {
    std::cerr << "GL message " << id << " (type " << type << ", severity " << severity << "): "
              << message << '\n';
}

void enableDiagnostics() {
    if (GLAD_GL_KHR_debug && glDebugMessageCallback) {
        glEnable(GL_DEBUG_OUTPUT);
        glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
        glDebugMessageCallback(debugMessage, nullptr);
        std::cout << "GL diagnostics=KHR_debug + glGetError\n";
    } else if (GLAD_GL_ARB_debug_output && glDebugMessageCallbackARB) {
        glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS_ARB);
        glDebugMessageCallbackARB(debugMessage, nullptr);
        std::cout << "GL diagnostics=ARB_debug_output + glGetError\n";
    } else {
        std::cout << "GL diagnostics=glGetError\n";
    }
}

const char* glString(GLenum key) {
    const auto* value = glGetString(key);
    if (!value) throw std::runtime_error("Cannot read OpenGL device information");
    return reinterpret_cast<const char*>(value);
}

int windowDepthBits() {
    GLint bits{};
    glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_DEPTH,
                                          GL_FRAMEBUFFER_ATTACHMENT_DEPTH_SIZE, &bits);
    checkGl("Default framebuffer depth attachment");
    if (bits <= 0) throw std::runtime_error("Window has no depth buffer");
    return bits;
}

struct Device {
    int depthBits = windowDepthBits();
    const char* vendor = glString(GL_VENDOR);
    const char* renderer = glString(GL_RENDERER);
    const char* version = glString(GL_VERSION);
    const char* glsl = glString(GL_SHADING_LANGUAGE_VERSION);
};

struct Dimensions {
    int width{}, height{}, fbWidth{}, fbHeight{};
    bool operator==(const Dimensions&) const = default;
};

Dimensions dimensions(GLFWwindow* window) {
    Dimensions d;
    glfwGetWindowSize(window, &d.width, &d.height);
    glfwGetFramebufferSize(window, &d.fbWidth, &d.fbHeight);
    return d;
}

const char* targetFormatName(GLenum format) {
    switch (format) {
    case GL_RGBA8: return "RGBA8";
    case GL_RGBA16F: return "RGBA16F";
    case GL_RGBA32F: return "RGBA32F";
    default: return "unallocated";
    }
}

const char* targetLayoutName(GLenum format, bool motion, bool history) {
    if (format == GL_RGBA8) return "display data";
    if (history) return "TAA history";
    return motion ? "motion MRT" : "HDR only";
}

class DiagnosticPanel {
    DiagnosticPanel() = default;

public:
    DiagnosticPanel(const DiagnosticPanel&) = delete;
    DiagnosticPanel& operator=(const DiagnosticPanel&) = delete;
    ~DiagnosticPanel() {
        if (openGLReady_) ImGui_ImplOpenGL3_Shutdown();
        if (glfwReady_) ImGui_ImplGlfw_Shutdown();
        if (context_) ImGui::DestroyContext(context_);
    }

    explicit DiagnosticPanel(GLFWwindow* window) : DiagnosticPanel() {
        IMGUI_CHECKVERSION();
        context_ = ImGui::CreateContext();
        ImGui::GetIO().IniFilename = nullptr;
        ImGui::StyleColorsDark();
        glfwReady_ = ImGui_ImplGlfw_InitForOpenGL(window, true);
        if (!glfwReady_) throw std::runtime_error("ImGui GLFW backend initialization failed");
        openGLReady_ = ImGui_ImplOpenGL3_Init("#version 410 core");
        if (!openGLReady_) throw std::runtime_error("ImGui OpenGL backend initialization failed");
    }

    void begin() const {
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
    }

    void controls(const Device& device, Dimensions size, bool vsync, std::optional<double> intervalMs,
                  DemoScene* scene, AssetScene* asset, PbrScene* gallery, const HdrTarget& target,
                  float& ev, bool& clampMode, IblSettings& ibl, ShadowSettings& shadow) const {
        ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Once);
        ImGui::SetNextWindowSizeConstraints(ImVec2(260, 0),
            ImVec2(405, static_cast<float>(std::max(100, size.height - 24))));
        if (ImGui::Begin("PBR-RenderLab", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::Text("Scene: %s", gallery ? (gallery->temporalDemo() ? "Temporal" : "PBR gallery") : asset ? "Assets" : scene ? "Geometry" : "Triangle (M0)");
            if (asset) asset->controls(static_cast<float>(size.fbWidth) / size.fbHeight);
            if (gallery) gallery->controls(static_cast<float>(size.fbWidth) / size.fbHeight);
            if (asset || gallery) {
                const bool lighting = usesLightingPass(gallery ? gallery->view() : asset->view());
                if (lighting) {
                    if (ibl.environment) iblControls(ibl);
                    if (shadow.map) shadowControls(shadow);
                    ImGui::SliderFloat("Exposure (EV)", &ev, -4, 4, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                    ImGui::Checkbox("Clamp instead of Reinhard", &clampMode);
                    if (target.color())
                        ImGui::Text("HDR: %d x %d %s + depth%d", target.width(), target.height(),
                                    targetFormatName(target.format()), target.depthBits());
                } else ImGui::TextUnformatted("Data view / exposure bypass");
            }
            if (scene) {
                ImGui::Separator();
                if (ImGui::RadioButton("Unlit", scene->mode == DebugView::Unlit)) scene->mode = DebugView::Unlit;
                ImGui::SameLine();
                if (ImGui::RadioButton("World Normal", scene->mode == DebugView::WorldNormal)) scene->mode = DebugView::WorldNormal;
                ImGui::SameLine();
                if (ImGui::RadioButton("Linear Depth", scene->mode == DebugView::LinearDepth)) scene->mode = DebugView::LinearDepth;
                if (scene->mode == DebugView::LinearDepth) ImGui::TextUnformatted("Eye depth: black 1 m / white 15 m");
                if (ImGui::Button("Reset camera (R)")) scene->camera.reset();
                const auto pos = scene->camera.position();
                const auto target = scene->camera.target();
                ImGui::Text("Eye:    %.2f  %.2f  %.2f", pos.x, pos.y, pos.z);
                ImGui::Text("Target: %.2f  %.2f  %.2f", target.x, target.y, target.z);
                ImGui::Text("FOV %.0f deg   Clip %.1f / %.0f m", scene->camera.fovDegrees(),
                            scene->camera.nearPlane(), scene->camera.farPlane());
                const auto scale = scene->ellipsoidPose.scale;
                ImGui::Text("Ellipsoid scale: %.2f  %.2f  %.2f", scale.x, scale.y, scale.z);
                ImGui::Separator();
                const auto meshInfo = [](const char* name, const Mesh& mesh) {
                    ImGui::Text("%-10s %5d vertices  %5d tris", name,
                                static_cast<int>(mesh.vertexCount()), static_cast<int>(mesh.triangleCount()));
                };
                meshInfo("Ground", scene->ground);
                meshInfo("Cube", scene->cube);
                meshInfo("Sphere x2", scene->sphere);
            }
            ImGui::Separator();
            ImGui::Text("Vendor: %s", device.vendor);
            ImGui::Text("Renderer: %s", device.renderer);
            ImGui::Text("OpenGL: %s", device.version);
            ImGui::Text("GLSL: %s", device.glsl);
            ImGui::Separator();
            ImGui::Text("Window: %d x %d", size.width, size.height);
            ImGui::Text("Framebuffer: %d x %d px", size.fbWidth, size.fbHeight);
            ImGui::Text("Depth buffer: %d bits", device.depthBits);
            ImGui::Text("VSync: %s", vsync ? "on (interval 1 requested)" : "request failed");
            if (intervalMs) ImGui::Text("Wall-clock frame interval: %.2f ms", *intervalMs);
            else ImGui::TextUnformatted("Wall-clock frame interval: measuring...");
        }
        ImGui::End();
    }

    void render() const {
        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    }

private:
    ImGuiContext* context_ = nullptr;
    bool glfwReady_ = false;
    bool openGLReady_ = false;
};

// Coordinates are fractions of the framebuffer, measured from its bottom left.
// Read the window back buffer after drawing and before glfwSwapBuffers.
void verifyPixels(Dimensions size) {
    glReadBuffer(GL_BACK);
    auto read = [&](const char* label, double x, double y) {
        std::array<GLubyte, 4> pixel{};
        glReadPixels(static_cast<int>(size.fbWidth * x), static_cast<int>(size.fbHeight * y),
                     1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel.data());
        std::cout << "smoke " << label << " rgb=(" << +pixel[0] << ',' << +pixel[1] << ',' << +pixel[2] << ") ";
        return pixel;
    };
    const auto background = read("background", 0.96, 0.95);
    std::cout << "expected=(9,12,19) tolerance=6 ";
    for (std::size_t i = 0; i < clearColor.size(); ++i) {
        if (std::abs(background[i] - clearColor[i] * 255.0f) > 6.0f) {
            std::cout << "FAIL\n";
            throw std::runtime_error("Smoke background pixel differs from the clear color");
        }
    }
    std::cout << "PASS\n";
    auto checkVertexColor = [&](const char* label, double x, double y, std::size_t channel) {
        const auto pixel = read(label, x, y);
        std::cout << "expected dominant >=140 and >= each other channel + 50 ";
        if (pixel[channel] < 140 || pixel[channel] < pixel[(channel + 1) % 3] + 50 ||
            pixel[channel] < pixel[(channel + 2) % 3] + 50) {
            std::cout << "FAIL\n";
            throw std::runtime_error(std::string("Smoke triangle pixel failed: ") + label);
        }
        std::cout << "PASS\n";
    };
    checkVertexColor("red",   0.32, 0.265, 0);
    checkVertexColor("green", 0.79, 0.270, 1);
    checkVertexColor("blue",  0.60, 0.710, 2);
}

void handleCamera(GLFWwindow* window, OrbitCamera& camera, bool& dragging) {
    const auto& io = ImGui::GetIO();
    if (!glfwGetWindowAttrib(window, GLFW_FOCUSED)) {
        dragging = false;
        return;
    }
    if (!io.WantCaptureKeyboard && ImGui::IsKeyPressed(ImGuiKey_R, false)) camera.reset();
    if (io.WantCaptureMouse || !ImGui::IsMouseDown(ImGuiMouseButton_Right)) dragging = false;
    if (io.WantCaptureMouse) return;
    if (io.MouseWheel != 0.0f) camera.zoom(io.MouseWheel);
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        dragging = true;
    } else if (dragging) {
        camera.orbit(-0.3f * io.MouseDelta.x, 0.3f * io.MouseDelta.y);
    }
}

void beginSceneFrame(Dimensions size) {
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDisable(GL_BLEND);
    glViewport(0, 0, size.fbWidth, size.fbHeight);
    glDisable(GL_FRAMEBUFFER_SRGB);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthRange(0.0, 1.0);
    glDepthMask(GL_TRUE);
    glFrontFace(GL_CCW);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glClearDepth(1.0);
    glClearColor(clearColor[0], clearColor[1], clearColor[2], 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

// Capture the displayed back buffer before overlays or smoke fixtures; PPM rows start at the top.
void captureDisplay(const std::filesystem::path& path, Dimensions size) {
    if (path.extension() != ".ppm") throw std::invalid_argument("--capture requires a .ppm filename");
    const int w = size.fbWidth, h = size.fbHeight;
    if (std::uint64_t(w) * h > 32u * 1024 * 1024) throw std::runtime_error("Capture exceeds 32 Mpixels");
    std::vector<unsigned char> image(static_cast<std::size_t>(w) * h * 3);
    GLint alignment{};
    glGetIntegerv(GL_PACK_ALIGNMENT, &alignment);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glReadBuffer(GL_BACK);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, image.data());
    glPixelStorei(GL_PACK_ALIGNMENT, alignment);
    checkGl("Capture display");
    std::ofstream out(path, std::ios::binary);
    out << "P6\n" << w << ' ' << h << "\n255\n";
    for (int y = h - 1; y >= 0; --y)
        out.write(reinterpret_cast<const char*>(image.data() + static_cast<std::size_t>(y) * w * 3), w * 3);
    out.close();
    if (!out) throw std::runtime_error("Cannot save capture " + utf8Text(path));
}

constexpr int benchmarkWidth = 800, benchmarkHeight = 600;

BenchmarkInfo experimentInfo(const Options& options, const PbrScene& gallery,
                             const Device& device, Dimensions size, bool intervalAccepted) {
    const auto eye = gallery.camera.position();
    std::ostringstream parameters;
    if (options.scene == Scene::Temporal) {
        parameters << "scope=" << options.benchmarkScope
                   << "; 24 opaque rigid instances; t=frame/60 s; EV=0 Reinhard; direct only; no shadows; "
                   << "front camera; vertical FOV=48; 8 Halton phases; history weight=.88; RGB clamp=on; "
                   << "swap interval 0 request accepted=" << (intervalAccepted ? "yes" : "no");
    } else parameters << "25 UV spheres + fixed receiver; columns r=0,.25,.5,.75,1; rows m=0,.25,.5,.75,1; "
               << "base=(.8,.32,.12); target=(0,0,0); eye=(" << eye.x << ',' << eye.y << ',' << eye.z
               << "); fov=" << gallery.camera.fovDegrees() << "; EV=0 Reinhard; "
               << "defaultLighting(origin,5.8): sun + first 2 points; environment="
               << (options.ibl ? "Studio Small 09, strength 1, yaw 0, sky on" : "off")
               << "; shadow=" << (options.shadowFilter == ShadowFilter::Off ? "off" :
                                   options.shadowFilter == ShadowFilter::Hard ? "hard" : "3x3 PCF")
               << "; shadow size=" << options.shadowSize << "; bias=.001; swap interval request accepted="
               << (intervalAccepted ? "yes" : "no");
    return {RENDERLAB_SOURCE_REVISION, RENDERLAB_BUILD_CONFIG, device.renderer, device.vendor,
            device.version, *options.benchmark, size.fbWidth, size.fbHeight,
            options.warmup, options.samples, false, parameters.str()};
}

void drawFrames(GLFWwindow* window, const std::filesystem::path& assets, const Device& device,
                bool vsync, const Options& options, bool& dragging) {
    std::optional<Triangle> triangle;
    std::optional<DemoScene> geometry;
    std::optional<AssetScene> asset;
    std::optional<PbrScene> gallery;
    HdrTarget hdr;
    std::optional<Presenter> presenter;
    std::optional<Environment> environment;
    std::optional<EnvironmentBackground> background;
    IblSettings ibl;
    std::optional<ShadowMap> shadowMap;
    ShadowSettings shadow;
    if (options.shadow) {
        shadowMap.emplace(assets / "shaders");
        shadow.map = &*shadowMap;
        shadow.enabled = options.shadowFilter != ShadowFilter::Off;
        shadow.pcf = options.shadowFilter == ShadowFilter::Pcf;
        shadow.resolution = options.shadowSize;
        shadow.preview = options.shadowPreview;
    }
    if (options.ibl) {
        const auto start = Clock::now();
        environment.emplace(assets / "shaders", loadPanorama(assets / "environments/studio_small_09_1k.hdr"));
        background.emplace(assets / "shaders");
        ibl.environment = &*environment;
        std::cout << "Environment bake wall ms=" << std::chrono::duration<double, std::milli>(Clock::now()-start).count()
                  << " (CPU load, allocation and GL submission)" << std::endl;
    }
    float ev = options.ev;
    bool clampMode = false;
    const auto initial = dimensions(window);
    const float aspect = initial.fbWidth > 0 && initial.fbHeight > 0
        ? static_cast<float>(initial.fbWidth) / initial.fbHeight : 1.0f;
    if (options.scene == Scene::Assets) asset.emplace(assets, options.model, options.view, aspect, options.normalMap);
    else if (options.scene == Scene::Pbr || options.scene == Scene::Temporal)
        gallery.emplace(assets, options.view, aspect, options.shadow, options.scene == Scene::Temporal);
    else if (options.scene == Scene::Triangle) triangle.emplace(assets / "shaders");
    else geometry.emplace(assets / "shaders");
    if (gallery || asset) presenter.emplace(assets / "shaders");
    std::optional<DiagnosticPanel> panel;
    std::optional<Benchmark> benchmark;
    if (!options.benchmark && !options.sequence) panel.emplace(window);
    if (options.sequence && !std::filesystem::create_directories(*options.sequence))
        throw std::invalid_argument("Sequence output must be a new directory");
    TemporalFrame frame;
    TemporalView temporalView = options.temporalView;
    std::optional<TemporalResolver> resolver;
    AaMode aa = options.aa;
    unsigned age = 0;
    bool pendingCameraCut = false;
    std::optional<unsigned> displayedPhase; // One-based, from the last completed jittered scene draw.
    const char* resetReason = "startup";
    float historyWeight = .88f;
    bool clipHistory = options.historyClip;
    std::size_t revision = 0;
    bool motionValid = false;
    bool paused = options.still;
    bool track = options.cameraTrack;
    bool frozen = false, cached = false, restoring = false;
    using TargetRequest = std::tuple<int,int,GLenum,bool,bool>;
    std::optional<TargetRequest> failedTarget;
    std::string targetError;
    double sceneTime = 0, previousTrackYaw = 0;
    int rendered = 0;
    int drawn = 0;
    constexpr int maxDrainFrames = 16;
    checkGl("Graphics initialization");
    Dimensions lastSize = dimensions(window);
    float lastDrawableAspect = aspect;
    std::optional<Clock::time_point> previousFrame;
    auto lastDrawableTime = Clock::now();
    int smokeFrames = 0;
    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();
        if (glfwWindowShouldClose(window)) break;
        const Dimensions size = dimensions(window);
        const auto now = Clock::now();
        if (gallery && gallery->temporalDemo() && size.fbWidth > 0 && size.fbHeight > 0) {
            const float nextAspect = float(size.fbWidth) / size.fbHeight;
            if (lastDrawableAspect != nextAspect) gallery->camera.reframeAspect(lastDrawableAspect, nextAspect);
            lastDrawableAspect = nextAspect;
        }
        if (size != lastSize) {
            std::cout << "window=" << size.width << 'x' << size.height
                      << " framebuffer=" << size.fbWidth << 'x' << size.fbHeight << std::endl;
            lastSize = size;
        }
        if (options.benchmark && (size.fbWidth != benchmarkWidth || size.fbHeight != benchmarkHeight ||
                          glfwGetWindowAttrib(window, GLFW_ICONIFIED)))
            throw std::runtime_error("Fixed benchmark requires a drawable 800 x 600 framebuffer");
        if (size.fbWidth <= 0 || size.fbHeight <= 0 || glfwGetWindowAttrib(window, GLFW_ICONIFIED)) {
            hdr.resize(0, 0);
            motionValid = false;
            age = 0;
            cached = false;
            restoring = true;
            failedTarget.reset();
            previousFrame.reset();
            dragging = false;
            if (options.smoke && now - lastDrawableTime > std::chrono::seconds(10)) {
                throw std::runtime_error("Smoke timed out waiting for a drawable framebuffer");
            }
            glfwWaitEventsTimeout(0.15);
            continue;
        }
        // Cocoa applies the backing-scale hint during the first event dispatch.
        if (options.benchmark && !benchmark)
            benchmark.emplace(experimentInfo(options, *gallery, device, size, vsync));
        lastDrawableTime = now;
        std::optional<double> intervalMs;
        if (previousFrame) intervalMs = std::chrono::duration<double, std::milli>(now - *previousFrame).count();
        previousFrame = now;

        const bool sampleThisFrame = options.smoke && smokeFrames == options.frames - 1;
        if (sampleThisFrame && options.receiverPose)
            setReceiverPose(*gallery, *options.receiverPose, static_cast<float>(size.fbWidth) / size.fbHeight);
        bool step = false;
        const auto previousAa = aa;
        const auto previousPreview = temporalView;
        const auto previousClip = clipHistory;
        const auto previousWeight = historyWeight;
        const auto previousIbl = ibl;
        const auto previousShadow = shadow;
        bool cameraCut = options.cutFrame != 0 && rendered + 1 == options.cutFrame;
        if (cameraCut) gallery->camera.orbit(47.f, 7.f);
        if (panel && !sampleThisFrame) {
            panel->begin();
            cameraCut |= !ImGui::GetIO().WantCaptureKeyboard && glfwGetWindowAttrib(window, GLFW_FOCUSED) &&
                ImGui::IsKeyPressed(ImGuiKey_R, false);
            if (gallery && gallery->temporalDemo() && !ImGui::GetIO().WantCaptureKeyboard &&
                glfwGetWindowAttrib(window, GLFW_FOCUSED)) {
                if (ImGui::IsKeyPressed(ImGuiKey_Space, false)) frozen = !frozen;
                step = frozen && ImGui::IsKeyPressed(ImGuiKey_N, false);
            }
            if (geometry) handleCamera(window, geometry->camera, dragging);
            if (asset) handleCamera(window, asset->camera, dragging);
            if (gallery) {
                const float before = gallery->camera.distance();
                handleCamera(window, gallery->camera, dragging);
                if (options.traceTemporal && ImGui::GetIO().MouseWheel != 0)
                    std::cout << "mouse-capture=" << static_cast<int>(ImGui::GetIO().WantCaptureMouse)
                              << " distance-before=" << before << " distance-after=" << gallery->camera.distance() << std::endl;
            }
            panel->controls(device, size, vsync, intervalMs, geometry ? &*geometry : nullptr,
                           asset ? &*asset : nullptr, gallery ? &*gallery : nullptr, hdr, ev, clampMode, ibl, shadow);
        }
        if (panel && !sampleThisFrame && (asset || gallery)) {
            ImGui::SetNextWindowPos(ImVec2(424, 12), ImGuiCond_Once);
            ImGui::SetNextWindowCollapsed(options.scene != Scene::Temporal && aa == AaMode::Off, ImGuiCond_Once);
            if (ImGui::Begin("Temporal", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
                const auto showLit = [&] { if (gallery) gallery->showLit(); else asset->showLit(); };
                int selectedAA = static_cast<int>(aa);
                if (ImGui::Combo("Antialiasing", &selectedAA, "Off\0Jitter only\0TAA\0")) {
                    aa = static_cast<AaMode>(selectedAA);
                    if (aa != AaMode::Off) showLit();
                    if (aa != AaMode::Taa && temporalView == TemporalView::Rejection) temporalView = TemporalView::Color;
                }
                if (aa == AaMode::Taa) {
                    ImGui::Checkbox("Clamp history to 3x3 RGB", &clipHistory);
                    ImGui::SliderFloat("History weight", &historyWeight, 0.f, .98f);
                }
                int preview = static_cast<int>(temporalView);
                if (ImGui::Combo("Preview", &preview, "Color\0Velocity (8 px)\0Validity\0History rejection\0")) {
                    temporalView = static_cast<TemporalView>(preview);
                    if (temporalView != TemporalView::Color) showLit();
                    if (temporalView == TemporalView::Rejection) aa = AaMode::Taa;
                }
                if (temporalView == TemporalView::Rejection) ImGui::TextWrapped("Green accepted, blue first, gray sky, yellow invalid, red depth.");
                if (asset || gallery) {
                    auto& camera = gallery ? gallery->camera : asset->camera;
                    float fov = camera.fovDegrees();
                    if (ImGui::SliderFloat("Continuous FOV", &fov, 28.f, 75.f)) camera.setFov(fov);
                    if (ImGui::Button("Cut to alternate FOV")) {
                        camera.setFov(fov > 50 ? 38.f : 62.f);
                        cameraCut = true;
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Camera cut")) {
                        camera.orbit(47.f, 7.f);
                        cameraCut = true;
                    }
                }
                if (options.scene == Scene::Temporal) {
                    ImGui::Checkbox("Freeze render (Space)", &frozen);
                    if (frozen && ImGui::Button("Single step (N)")) step = true;
                    ImGui::Checkbox("Pause simulation", &paused);
                    ImGui::Checkbox("Camera trajectory", &track);
                    ImGui::Text("Scene time %.3f s", sceneTime);
                }
            }
            ImGui::End();
        }
        // Append status after drawing so the overlay and scene refer to the same sample.
        const auto renderPanel = [&] {
            if (asset || gallery) {
                if (ImGui::Begin("Temporal", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
                    const unsigned historyAge = hdr.hasHistory() ? age : 0;
                    if (displayedPhase) ImGui::Text("History %u frames, last rendered phase %u/8", historyAge, *displayedPhase);
                    else ImGui::Text("History %u frames, last rendered phase: none", historyAge);
                    ImGui::Text("Last reset: %s", resetReason);
                }
                ImGui::End();
            }
            panel->render();
        };
        if (options.scene == Scene::Temporal) {
            if (rendered && !paused && (!frozen || step)) sceneTime += options.smoke || options.runFrames || benchmark || step
                ? 1.0 / 60.0 : std::min(intervalMs.value_or(0.0) * .001, .1);
            gallery->setTime(sceneTime);
            const double yaw = 16 * std::sin(.5 * sceneTime);
            if (track) gallery->camera.orbit(static_cast<float>(yaw - previousTrackYaw), 0);
            previousTrackYaw = yaw;
        }
        const int sample = drawn - options.warmup;
        const bool measuring = benchmark && sample >= 0 && sample < options.samples;
        const auto beginTiming = [&](std::string_view scope) {
            if (measuring && scope == options.benchmarkScope) benchmark->begin(sample, intervalMs);
        };
        const auto endTiming = [&](std::string_view scope) {
            if (measuring && scope == options.benchmarkScope) benchmark->end();
        };
        if (benchmark && sample >= options.samples) benchmark->poll();
        beginTiming("total");
        const MaterialView mode = gallery ? gallery->view() : asset ? asset->view() : MaterialView::BaseColor;
        const bool lighting = usesLightingPass(mode);
        const bool temporalLit = mode == MaterialView::Lit && !shadow.preview;
        const bool resolve = temporalLit && aa == AaMode::Taa;
        const bool motion = temporalLit && (aa != AaMode::Off || temporalView != TemporalView::Color || options.sequence ||
            options.benchmark == "temporal-motion");
        const auto currentRevision = gallery ? gallery->revision() : asset ? asset->revision() : 0;
        const auto format = lighting && (ibl.environment || (gallery ? gallery->lights : asset->lights).needsFloat32())
            ? GL_RGBA32F : GL_RGBA16F;
        // Data shaders already produce display RGB. Retain those exact normalized bytes
        // for the temporal demo; other scenes keep their existing default-framebuffer path.
        const bool cachedData = !lighting && options.scene == Scene::Temporal && panel && !sampleThisFrame;
        const GLenum targetFormat = cachedData ? GL_RGBA8 : format;
        const bool needsTarget = lighting || cachedData;
        const bool newTargets = needsTarget && (hdr.width() != size.fbWidth || hdr.height() != size.fbHeight ||
            hdr.format() != targetFormat || bool(hdr.motion()) != motion || hdr.hasHistory() != resolve);
        const auto presentData = [&] {
            hdr.bindRead();
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
            glDrawBuffer(GL_BACK);
            glDisable(GL_SCISSOR_TEST);
            glDisable(GL_FRAMEBUFFER_SRGB);
            glBlitFramebuffer(0, 0, hdr.width(), hdr.height(), 0, 0, size.fbWidth, size.fbHeight,
                              GL_COLOR_BUFFER_BIT, GL_NEAREST);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
        };
        const TargetRequest request{size.fbWidth, size.fbHeight, targetFormat, motion, resolve};
        // The suppression belongs to one continuous request, even when switching
        // back to a configuration already satisfied by the retained framebuffer.
        if (!needsTarget || failedTarget != request || previousAa != aa) failedTarget.reset();
        if (newTargets) {
            if (!failedTarget) {
                try {
                    hdr.resize(size.fbWidth, size.fbHeight, targetFormat, motion, resolve);
                } catch (const std::runtime_error& e) {
                    if (!panel || options.smoke || options.runFrames) throw;
                    failedTarget = request;
                    targetError = e.what();
                    std::cerr << "Retaining previous framebuffer: " << targetError << std::endl;
                }
            }
            if (failedTarget) {
                // The retained history still predates this cut. Defer its reset until a motion frame commits.
                if (cameraCut) pendingCameraCut = true;
                beginSceneFrame(size);
                if (hdr.format() == GL_RGBA8) presentData();
                else if (hdr.color()) presenter->drawColor(hdr.hasHistory() ? hdr.historyColor() : hdr.color(),
                                                          size.fbWidth, size.fbHeight, ev, clampMode);
                ImGui::Begin("Framebuffer allocation");
                ImGui::Text("Requested: %d x %d %s (%s)", size.fbWidth, size.fbHeight,
                            targetFormatName(targetFormat), targetLayoutName(targetFormat, motion, resolve));
                if (hdr.color())
                    ImGui::Text("Retained: %d x %d %s (%s)", hdr.width(), hdr.height(), targetFormatName(hdr.format()),
                                targetLayoutName(hdr.format(), hdr.motion() != 0, hdr.hasHistory()));
                else ImGui::TextUnformatted("Retained: no drawable target");
                ImGui::TextWrapped("%s. Resize or reselect the AA mode after leaving it.", targetError.c_str());
                ImGui::End();
                renderPanel();
                glfwSwapBuffers(window);
                glfwWaitEventsTimeout(.08);
                continue;
            }
            std::cout << "HDR " << hdr.width() << 'x' << hdr.height() << ' ' << targetFormatName(hdr.format())
                      << " depthBits=" << hdr.depthBits() << std::endl;
        }
        const char* invalidate = nullptr;
        if (restoring) invalidate = "drawable restored";
        else if (previousAa != aa || previousPreview != temporalView) invalidate = "AA / diagnostic view";
        else if (cameraCut || (motion && pendingCameraCut)) invalidate = "camera cut";
        else if (currentRevision != revision) invalidate = "scene controls or camera reset";
        else if (!(previousIbl == ibl) || !(previousShadow == shadow)) invalidate = "lighting / shadow settings";
        else if (previousWeight != historyWeight || previousClip != clipHistory) invalidate = "resolve parameters";
        else if (newTargets) invalidate = "drawable / attachment layout";
        else if (motion != motionValid) invalidate = "Lit path";
        if (invalidate) {
            resetReason = invalidate;
            age = 0;
        }
        restoring = false;
        revision = currentRevision;
        // The read index already names the last complete canonical image on a held UI frame.
        if (cached && frozen && !step && !invalidate && panel && !sampleThisFrame) {
            if (cachedData) presentData();
            else if (lighting && shadow.preview) shadowMap->preview(size.fbWidth, size.fbHeight);
            else if (resolve && temporalView == TemporalView::Rejection) resolver->drawReasons(hdr);
            else if (motion && (temporalView == TemporalView::Velocity || temporalView == TemporalView::Validity))
                presenter->drawMotion(hdr, temporalView == TemporalView::Validity);
            else presenter->drawColor(resolve ? hdr.historyColor() : hdr.color(), size.fbWidth, size.fbHeight, ev, clampMode);
            renderPanel();
            checkGl("Frozen frame");
            glfwSwapBuffers(window);
            if (options.traceTemporal)
                std::cout << "temporal event=hold age=" << age << " time=" << sceneTime << " phase=" << (static_cast<int>(displayedPhase.value_or(0)) - 1) << '\n';
            if (++rendered == options.runFrames) return;
            continue;
        }
        beginTiming("scene");
        glm::vec2 jitterUV(0);
        std::optional<unsigned> drawPhase;
        if (motion) {
            if (aa != AaMode::Off) {
                constexpr std::array<float,8> x{0,-.25f,.25f,-.375f,.125f,-.125f,.375f,-.4375f};
                constexpr std::array<float,8> y{-1.f/6,1.f/6,-7.f/18,-1.f/18,5.f/18,-5.f/18,1.f/18,7.f/18};
                const auto k = age % 8;
                drawPhase = k + 1;
                jitterUV = {x[k] / size.fbWidth, y[k] / size.fbHeight};
            }
            const auto& cam = gallery ? gallery->camera : asset->camera;
            frame.begin(cam.view(), cam.projection(size.fbWidth, size.fbHeight), jitterUV, age == 0);
        }
        if (needsTarget) {
            if (lighting && shadowMap && (shadow.enabled || shadow.preview)) {
                const auto& lights = gallery ? gallery->lights : asset->lights;
                shadowMap->resize(shadow.resolution);
                const auto low = gallery ? gallery->boundsLow() : asset->boundsLow();
                const auto high = gallery ? gallery->boundsHigh() : asset->boundsHigh();
                shadowMap->begin(fitShadow(low, high, lights.directional.direction));
                if (gallery) gallery->drawDepth(*shadowMap);
                else asset->drawDepth(*shadowMap);
            }
            hdr.begin();
            if (cachedData) {
                const float backgroundColor[]{clearColor[0], clearColor[1], clearColor[2], 1.f};
                glClearBufferfv(GL_COLOR, 0, backgroundColor);
            }
            if (background && ibl.background && mode == MaterialView::Lit) {
                const auto& camera = gallery ? gallery->camera : asset->camera;
                glDrawBuffer(GL_COLOR_ATTACHMENT0);
                auto projection = camera.projection(size.fbWidth, size.fbHeight);
                for (int c = 0; c < 4; ++c) {
                    projection[c][0] += 2 * jitterUV.x * projection[c][3];
                    projection[c][1] += 2 * jitterUV.y * projection[c][3];
                }
                background->draw(ibl, camera.view(), projection);
                hdr.enableSceneOutputs();
            }
        } else beginSceneFrame(size);
        if (geometry) geometry->draw(size.fbWidth, size.fbHeight);
        else if (asset) asset->draw(size.fbWidth, size.fbHeight, ibl, shadow, motion ? &frame : nullptr);
        else if (gallery) gallery->draw(size.fbWidth, size.fbHeight, ibl, shadow, motion ? &frame : nullptr);
        else triangle->draw();
        endTiming("scene");
        if (resolve) {
            beginTiming("resolve");
            if (!resolver) resolver.emplace(assets / "shaders");
            resolver->draw(hdr, frame, historyWeight, clipHistory);
            endTiming("resolve");
        }
        beginTiming("present");
        if (resolve && temporalView == TemporalView::Rejection)
            resolver->drawReasons(hdr);
        else if (motion && (temporalView == TemporalView::Velocity || temporalView == TemporalView::Validity))
            presenter->drawMotion(hdr, temporalView == TemporalView::Validity);
        else if (resolve) presenter->drawColor(hdr.resolvedColor(), size.fbWidth, size.fbHeight, ev, clampMode);
        else if (lighting) presenter->draw(hdr, size.fbWidth, size.fbHeight, ev, clampMode);
        else if (cachedData) presentData();
        if (lighting && shadow.preview) shadowMap->preview(size.fbWidth, size.fbHeight);
        endTiming("present");
        endTiming("total");
        if (options.sequence) {
            const char* name = aa == AaMode::Off ? "off" : resolve ? "taa" : "jitter-only";
            captureTemporalFrame(*options.sequence, rendered, hdr, resolve, sceneTime, aa == AaMode::Off ? 0 : age % 8,
                resolve ? age : 0, jitterUV, name, resolve && clipHistory, resetReason);
        }
        if (sampleThisFrame) {
            if (options.capture) captureDisplay(*options.capture, size);
            if (lighting && !shadowMap) verifyPbrDisplay(hdr, gallery ? &*gallery : nullptr, mode);
            if (options.scene == Scene::Temporal) {
                verifyTemporalMotion(assets);
                verifyTemporalResolve(assets);
                verifyTemporalReprojection(assets);
                verifyTemporalClip(assets);
                verifyTemporalTargets(assets);
            }
            else if (options.receiverPose) verifyReceiverPixel(*gallery, hdr, *options.receiverPose);
            else if (shadowMap) verifyShadow(assets);
            else if (environment) verifyIbl(assets, *environment);
            else if (gallery) {
                if (!gallery->temporalDemo() && (mode == MaterialView::Metallic || mode == MaterialView::Roughness))
                    verifyGalleryData(*gallery, mode, size.fbWidth, size.fbHeight);
                verifyPbrPixels(assets, *presenter, size.fbWidth, size.fbHeight);
                verifyHdrOwnership(*presenter);
            } else if (geometry) verifyGeometryPixels(geometry->program, size.fbWidth, size.fbHeight);
            else if (asset && !lighting) {
                const int displayed = asset->verifyDisplayedFixture(size.fbWidth, size.fbHeight);
                verifyAssetPixels(assets, size.fbWidth, size.fbHeight, displayed);
            }
            else if (triangle) verifyPixels(size);
        }
        if (resolve) hdr.commitHistory();
        if (motion) {
            frame.commit();
            pendingCameraCut = false;
            ++age;
        }
        motionValid = motion;
        cached = needsTarget;
        displayedPhase = drawPhase;
        if (panel && !sampleThisFrame) renderPanel();
        if (!benchmark) checkGl("Rendering frame");
        glfwSwapBuffers(window);
        if (options.traceTemporal)
            std::cout << "temporal event=draw age=" << age << " time=" << sceneTime << " phase=" << (static_cast<int>(displayedPhase.value_or(0)) - 1)
                      << " ev=" << ev << " clamp=" << clampMode << " revision=" << currentRevision
                      << " iblYaw=" << ibl.rotationDegrees << " iblIntensity=" << ibl.intensity << " iblDiffuse=" << ibl.diffuse
                      << " normalMap=" << (asset && asset->normalMapEnabled()) << " vertices=" << (asset ? asset->metadata().vertices : 0)
                      << " reason=" << resetReason << '\n';
        if (++rendered == options.runFrames) return;
        if (benchmark) {
            ++drawn;
            const int drain = drawn - options.warmup - options.samples;
            if (drain >= 0 && (!benchmark->hasPending() || drain >= maxDrainFrames)) {
                auto json = *options.output, csv = *options.output;
                benchmark->write(json.replace_extension(".json"));
                benchmark->write(csv.replace_extension(".csv"));
                return;
            }
        }
        if (options.smoke && ++smokeFrames == options.frames) {
            std::cout << "smoke passed: " << smokeFrames << " drawn frames\n";
            return;
        }
    }
    if (options.sequence) throw std::runtime_error("Window closed before sequence completed");
    if (benchmark) throw std::runtime_error("Window closed before benchmark completed");
    if (options.smoke) throw std::runtime_error("Window closed before smoke verification completed");
}

} // namespace

int runRenderer(const std::filesystem::path& assets, const Options& options) {
    bool dragging = false;
    GlfwSession session;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifdef __APPLE__
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
#endif
    glfwWindowHint(GLFW_DEPTH_BITS, 24);
    const bool fixedSize = options.benchmark || options.receiverPose || options.pixelWidth;
    if (fixedSize) {
        glfwWindowHint(GLFW_SCALE_FRAMEBUFFER, GLFW_FALSE);
        glfwWindowHint(GLFW_RESIZABLE, GLFW_FALSE);
    }
    using Window = std::unique_ptr<GLFWwindow, decltype(&glfwDestroyWindow)>;
    Window window(glfwCreateWindow(options.pixelWidth ? options.pixelWidth : fixedSize ? benchmarkWidth : 1200,
                                   options.pixelHeight ? options.pixelHeight : fixedSize ? benchmarkHeight : 700, "PBR-RenderLab Material Lab", nullptr, nullptr), glfwDestroyWindow);
    if (!window) throw std::runtime_error("Cannot create an OpenGL 4.1 Core window");
    glfwMakeContextCurrent(window.get());
    if (glfwGetCurrentContext() != window.get()) throw std::runtime_error("Cannot make OpenGL context current");
    if (!gladLoadGL(glfwGetProcAddress)) throw std::runtime_error("Cannot load OpenGL functions");
    if (!GLAD_GL_VERSION_4_1) {
        throw std::runtime_error(std::string("OpenGL 4.1 required, received ") + glString(GL_VERSION));
    }
    GLint major{}, minor{}, profile{};
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    glGetIntegerv(GL_CONTEXT_PROFILE_MASK, &profile);
    if (major < 4 || (major == 4 && minor < 1) || !(profile & GL_CONTEXT_CORE_PROFILE_BIT)) {
        throw std::runtime_error(std::string("OpenGL 4.1 Core required, received ") + glString(GL_VERSION));
    }
    if (!options.benchmark) enableDiagnostics();
    const Device device;
#if defined(__APPLE__)
    constexpr auto os = "macOS";
#elif defined(_WIN32)
    constexpr auto os = "Windows";
#else
    constexpr auto os = "Unix";
#endif
    glfwGetError(nullptr);
    glfwSwapInterval(options.benchmark ? 0 : 1);
    const bool vsync = glfwGetError(nullptr) == GLFW_NO_ERROR;
    const auto size = dimensions(window.get());
    std::cout << "OS=" << os << " build=" << RENDERLAB_BUILD_CONFIG
              << "\nGL_VENDOR=" << device.vendor << "\nGL_RENDERER=" << device.renderer
              << "\nGL_VERSION=" << device.version << " (queried " << major << '.' << minor << " Core)"
              << "\nGLSL=" << device.glsl << "\nVSync=" << (vsync ? (options.benchmark ? "interval 0 requested" : "interval 1 requested") : "request failed")
              << "\nwindow=" << size.width << 'x' << size.height
              << " framebuffer=" << size.fbWidth << 'x' << size.fbHeight
              << "\ndepthBits=" << device.depthBits << " framebufferSRGB=disabled"
              << "\nscene=" << (options.scene == Scene::Temporal ? "temporal" : options.scene == Scene::Pbr ? "pbr" : options.scene == Scene::Assets ? "assets" : options.scene == Scene::Geometry ? "geometry" : "triangle")
              << "\nassets=" << utf8Text(assets) << std::endl;
    glfwSetKeyCallback(window.get(), [](GLFWwindow* w, int key, int, int action, int) {
        if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS) {
            std::cout << "exit=Escape" << std::endl;
            glfwSetWindowShouldClose(w, GLFW_TRUE);
        }
    });
    glfwSetWindowCloseCallback(window.get(), [](GLFWwindow*) { std::cout << "exit=window-close" << std::endl; });
    glfwSetWindowIconifyCallback(window.get(), [](GLFWwindow*, int iconified) {
        std::cout << "window=" << (iconified ? "iconified" : "restored") << std::endl;
    });
    glfwSetWindowUserPointer(window.get(), &dragging);
    glfwSetWindowFocusCallback(window.get(), [](GLFWwindow* w, int focused) {
        std::cout << "focus=" << (focused ? "gained" : "lost") << std::endl;
        if (!focused) *static_cast<bool*>(glfwGetWindowUserPointer(w)) = false;
    });
    if (options.memoryCheck) verifyAssetMemorySwitch(assets);
    else drawFrames(window.get(), assets, device, vsync, options, dragging);
    checkGl("Graphics shutdown");
    return 0;
}

} // namespace renderlab
