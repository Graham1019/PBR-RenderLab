#include "renderer.hpp"
#include "asset_scene.hpp"
#include "asset_smoke.hpp"
#include "demo_scene.hpp"
#include "geometry_smoke.hpp"
#include "path_text.hpp"
#include "triangle.hpp"

#include <GLFW/glfw3.h>
#include <imgui.h>
#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_opengl3.h>

#include <array>
#include <chrono>
#include <cmath>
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
                  DemoScene* scene, AssetScene* asset) const {
        ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Once);
        if (ImGui::Begin("PBR-RenderLab  /  M2", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::Text("Scene: %s", asset ? "Assets" : scene ? "Geometry" : "Triangle (M0)");
            if (asset) asset->controls(static_cast<float>(size.fbWidth) / size.fbHeight);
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

void drawFrames(GLFWwindow* window, const std::filesystem::path& assets, const Device& device,
                bool vsync, const Options& options, bool& dragging) {
    std::optional<Triangle> triangle;
    std::optional<DemoScene> geometry;
    std::optional<AssetScene> asset;
    const auto initial = dimensions(window);
    if (options.scene == Scene::Assets)
        asset.emplace(assets, options.model, options.view,
                      initial.fbWidth > 0 && initial.fbHeight > 0 ? static_cast<float>(initial.fbWidth) / initial.fbHeight : 1.0f);
    else if (options.scene == Scene::Triangle) triangle.emplace(assets / "shaders");
    else geometry.emplace(assets / "shaders");
    DiagnosticPanel panel(window);
    checkGl("Graphics initialization");
    Dimensions lastSize = dimensions(window);
    std::optional<Clock::time_point> previousFrame;
    auto lastDrawableTime = Clock::now();
    int smokeFrames = 0;
    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();
        if (glfwWindowShouldClose(window)) break;
        const Dimensions size = dimensions(window);
        const auto now = Clock::now();
        if (size != lastSize) {
            std::cout << "window=" << size.width << 'x' << size.height
                      << " framebuffer=" << size.fbWidth << 'x' << size.fbHeight << std::endl;
            lastSize = size;
        }
        if (size.fbWidth <= 0 || size.fbHeight <= 0 || glfwGetWindowAttrib(window, GLFW_ICONIFIED)) {
            previousFrame.reset();
            dragging = false;
            if (options.smoke && now - lastDrawableTime > std::chrono::seconds(10)) {
                throw std::runtime_error("Smoke timed out waiting for a drawable framebuffer");
            }
            glfwWaitEventsTimeout(0.15);
            continue;
        }
        lastDrawableTime = now;
        std::optional<double> intervalMs;
        if (previousFrame) intervalMs = std::chrono::duration<double, std::milli>(now - *previousFrame).count();
        previousFrame = now;

        const bool sampleThisFrame = options.smoke && smokeFrames == options.frames - 1;
        if (!sampleThisFrame) {
            panel.begin();
            if (geometry) handleCamera(window, geometry->camera, dragging);
            if (asset) handleCamera(window, asset->camera, dragging);
            panel.controls(device, size, vsync, intervalMs, geometry ? &*geometry : nullptr, asset ? &*asset : nullptr);
        }
        beginSceneFrame(size);
        if (geometry) geometry->draw(size.fbWidth, size.fbHeight);
        else if (asset) asset->draw(size.fbWidth, size.fbHeight);
        else triangle->draw();
        if (sampleThisFrame) {
            if (geometry) verifyGeometryPixels(geometry->program, size.fbWidth, size.fbHeight);
            else if (asset) {
                const int displayed = asset->verifyDisplayedFixture(size.fbWidth, size.fbHeight);
                verifyAssetPixels(assets, size.fbWidth, size.fbHeight, displayed);
            }
            else verifyPixels(size);
        } else {
            panel.render();
        }
        checkGl("Rendering frame");
        glfwSwapBuffers(window);
        if (options.smoke && ++smokeFrames == options.frames) {
            std::cout << "smoke passed: " << smokeFrames << " drawn frames\n";
            return;
        }
    }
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
    using Window = std::unique_ptr<GLFWwindow, decltype(&glfwDestroyWindow)>;
    Window window(glfwCreateWindow(1200, 700, "PBR-RenderLab M2", nullptr, nullptr), glfwDestroyWindow);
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
    enableDiagnostics();
    const Device device;
#if defined(__APPLE__)
    constexpr auto os = "macOS";
#elif defined(_WIN32)
    constexpr auto os = "Windows";
#else
    constexpr auto os = "Unix";
#endif
    glfwGetError(nullptr);
    glfwSwapInterval(1);
    const bool vsync = glfwGetError(nullptr) == GLFW_NO_ERROR;
    const auto size = dimensions(window.get());
    std::cout << "OS=" << os << " build=" << RENDERLAB_BUILD_CONFIG
              << "\nGL_VENDOR=" << device.vendor << "\nGL_RENDERER=" << device.renderer
              << "\nGL_VERSION=" << device.version << " (queried " << major << '.' << minor << " Core)"
              << "\nGLSL=" << device.glsl << "\nVSync=" << (vsync ? "interval 1 requested" : "request failed")
              << "\nwindow=" << size.width << 'x' << size.height
              << " framebuffer=" << size.fbWidth << 'x' << size.fbHeight
              << "\ndepthBits=" << device.depthBits << " framebufferSRGB=disabled"
              << "\nscene=" << (options.scene == Scene::Assets ? "assets" : options.scene == Scene::Geometry ? "geometry" : "triangle")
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
        if (!focused) *static_cast<bool*>(glfwGetWindowUserPointer(w)) = false;
    });
    drawFrames(window.get(), assets, device, vsync, options, dragging);
    checkGl("Graphics shutdown");
    return 0;
}

} // namespace renderlab
