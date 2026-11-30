#include "renderer.hpp"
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

struct Device {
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
public:
    DiagnosticPanel() = default;
    DiagnosticPanel(const DiagnosticPanel&) = delete;
    DiagnosticPanel& operator=(const DiagnosticPanel&) = delete;
    ~DiagnosticPanel() {
        if (openGLReady_) ImGui_ImplOpenGL3_Shutdown();
        if (glfwReady_) ImGui_ImplGlfw_Shutdown();
        if (context_) ImGui::DestroyContext(context_);
    }

    void initialize(GLFWwindow* window) {
        IMGUI_CHECKVERSION();
        context_ = ImGui::CreateContext();
        ImGui::GetIO().IniFilename = nullptr;
        ImGui::StyleColorsDark();
        glfwReady_ = ImGui_ImplGlfw_InitForOpenGL(window, true);
        if (!glfwReady_) throw std::runtime_error("ImGui GLFW backend initialization failed");
        openGLReady_ = ImGui_ImplOpenGL3_Init("#version 410 core");
        if (!openGLReady_) throw std::runtime_error("ImGui OpenGL backend initialization failed");
    }

    void draw(const Device& device, Dimensions size, bool vsync, std::optional<double> intervalMs) const {
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Once);
        if (ImGui::Begin("M0 | Diagnostics", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::Text("Vendor: %s", device.vendor);
            ImGui::Text("Renderer: %s", device.renderer);
            ImGui::Text("OpenGL: %s", device.version);
            ImGui::Text("GLSL: %s", device.glsl);
            ImGui::Separator();
            ImGui::Text("Window: %d x %d", size.width, size.height);
            ImGui::Text("Framebuffer: %d x %d px", size.fbWidth, size.fbHeight);
            ImGui::Text("VSync: %s", vsync ? "on (interval 1 requested)" : "request failed");
            if (intervalMs) ImGui::Text("Wall-clock frame interval: %.2f ms", *intervalMs);
            else ImGui::TextUnformatted("Wall-clock frame interval: measuring...");
        }
        ImGui::End();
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
        std::cout << "smoke " << label << " rgb=(" << +pixel[0] << ',' << +pixel[1] << ',' << +pixel[2] << ")\n";
        return pixel;
    };
    const auto background = read("background", 0.96, 0.95);
    for (std::size_t i = 0; i < clearColor.size(); ++i) {
        if (std::abs(background[i] - clearColor[i] * 255.0f) > 6.0f) {
            throw std::runtime_error("Smoke background pixel differs from the clear color");
        }
    }
    auto checkVertexColor = [&](const char* label, double x, double y, std::size_t channel) {
        const auto pixel = read(label, x, y);
        if (pixel[channel] < 140 || pixel[channel] < pixel[(channel + 1) % 3] + 50 ||
            pixel[channel] < pixel[(channel + 2) % 3] + 50) {
            throw std::runtime_error(std::string("Smoke triangle pixel failed: ") + label);
        }
    };
    checkVertexColor("red",   0.32, 0.265, 0);
    checkVertexColor("green", 0.79, 0.270, 1);
    checkVertexColor("blue",  0.60, 0.710, 2);
}

void drawFrames(GLFWwindow* window, const std::filesystem::path& assets, const Device& device,
                bool vsync, bool smoke, int frames) {
    Triangle triangle;
    triangle.initialize(assets / "shaders");
    DiagnosticPanel panel;
    panel.initialize(window);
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
            if (smoke && now - lastDrawableTime > std::chrono::seconds(10)) {
                throw std::runtime_error("Smoke timed out waiting for a drawable framebuffer");
            }
            glfwWaitEventsTimeout(0.15);
            continue;
        }
        lastDrawableTime = now;
        std::optional<double> intervalMs;
        if (previousFrame) intervalMs = std::chrono::duration<double, std::milli>(now - *previousFrame).count();
        previousFrame = now;

        glViewport(0, 0, size.fbWidth, size.fbHeight);
        glClearColor(clearColor[0], clearColor[1], clearColor[2], 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        triangle.draw();
        const bool sampleThisFrame = smoke && smokeFrames == frames - 1;
        if (sampleThisFrame) verifyPixels(size);
        else panel.draw(device, size, vsync, intervalMs);
        checkGl("Rendering frame");
        glfwSwapBuffers(window);
        if (smoke && ++smokeFrames == frames) {
            std::cout << "smoke passed: " << smokeFrames << " drawn frames\n";
            return;
        }
    }
    if (smoke) throw std::runtime_error("Window closed before smoke verification completed");
}

} // namespace

int runRenderer(const std::filesystem::path& assets, bool smoke, int frames) {
    GlfwSession session;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifdef __APPLE__
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
#endif
    using Window = std::unique_ptr<GLFWwindow, decltype(&glfwDestroyWindow)>;
    Window window(glfwCreateWindow(960, 640, "PBR-RenderLab M0", nullptr, nullptr), glfwDestroyWindow);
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
    drawFrames(window.get(), assets, device, vsync, smoke, frames);
    checkGl("Graphics shutdown");
    return 0;
}

} // namespace renderlab
