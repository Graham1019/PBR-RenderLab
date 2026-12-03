#include "temporal_smoke.hpp"

#include "asset_gpu.hpp"
#include "hdr.hpp"
#include "temporal_frame.hpp"
#include "temporal_resolver.hpp"

#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/trigonometric.hpp>

#include <algorithm>
#include <array>
#include <fstream>
#include <random>
#include <utility>
#include <vector>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace renderlab {
namespace {
constexpr int side = 65;
constexpr int center = side / 2;
constexpr glm::mat4 identity{1};
constexpr glm::vec3 facing{0, 0, 1};

glm::mat4 offset(float x, float y, float z) {
    return glm::translate(identity, {x, y, z});
}

Mesh sheet(bool slope) {
    MeshData data;
    if (slope) {
        // Image-space NDC corners (-.5,-.5), (.5,-.5), (0,.5) at depths 2,4,8.
        data.vertices = {{{-1,-1,-2},facing,{}}, {{2,-2,-4},facing,{}}, {{0,4,-8},facing,{}}};
        data.indices = {0,1,2};
    } else {
        data.vertices = {{{-3,-3,-4},facing,{}}, {{3,-3,-4},facing,{}},
                         {{3,3,-4},facing,{}}, {{-3,3,-4},facing,{}}};
        data.indices = {0,1,2, 0,2,3};
    }
    return Mesh(data);
}

struct State {
    glm::mat4 view{1}, model{1};
    float nearPlane{1}, farPlane{20};
    int id{42};
    glm::vec2 jitter{};
    float fovDegrees{90};
};

struct Pixel {
    std::array<float,4> motion{}, color{};
    float currentDepth{};
};

Pixel readPixel(const HdrTarget& target, int x, int y) {
    Pixel value;
    target.bindRead();
    glReadPixels(x, y, 1, 1, GL_RGBA, GL_FLOAT, value.color.data());
    glReadBuffer(GL_COLOR_ATTACHMENT1);
    glReadPixels(x, y, 1, 1, GL_RGBA, GL_FLOAT, value.motion.data());
    glReadBuffer(GL_COLOR_ATTACHMENT2);
    glReadPixels(x, y, 1, 1, GL_RED, GL_FLOAT, &value.currentDepth);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    return value;
}

struct Probe {
    HdrTarget target;
    MaterialProgram material;
    const char* stage;
    int assertions{};

    explicit Probe(const std::filesystem::path& assets, bool history = false)
        : material(assets / "shaders"), stage(history ? "T2" : "T1") {
        target.resize(side, side, GL_RGBA32F, true, history);
    }

    void draw(const Mesh& mesh, TemporalFrame& frame, const State& state, bool reset) {
        const auto projection = glm::perspectiveRH_NO(glm::radians(state.fovDegrees), 1.f,
                                                       state.nearPlane, state.farPlane);
        frame.begin(state.view, projection, state.jitter, reset);
        target.begin();
        material.begin(state.view, projection, MaterialView::Lit, false, {}, {}, {}, {}, &frame);
        material.transform(state.model, glm::mat3(state.model), &frame, state.id);
        material.factors(glm::vec4(1), {0,1,1,1}, {2,3,4}, 0);
        mesh.draw();
    }

    Pixel pair(const Mesh& mesh, const State& previous = {}, const State& current = {},
               int x = center, int y = center) {
        TemporalFrame frame;
        draw(mesh, frame, previous, true);
        frame.commit();
        draw(mesh, frame, current, false);
        return readPixel(target, x, y);
    }

    void expect(const char* label, double observed, double reference, double tolerance = .00003) {
        ++assertions;
        std::cout << stage << ' ' << label << " measured=" << std::setprecision(9) << observed
                  << " expected=" << reference << " abs=" << tolerance << '\n';
        if (!std::isfinite(observed) || std::abs(observed - reference) > tolerance)
            throw std::runtime_error(std::string(stage) + " motion assertion: " + label);
    }
};

} // namespace

void verifyTemporalMotion(const std::filesystem::path& assets) {
    Probe probe(assets);
    const auto plane = sheet(false);
    const auto slope = sheet(true);

    const auto stationary = probe.pair(plane);
    probe.expect("static validity", stationary.motion[3], 1);
    probe.expect("static x", stationary.motion[0], 0);
    probe.expect("static y", stationary.motion[1], 0);
    probe.expect("current raw depth", stationary.currentDepth, 4);
    probe.expect("expected previous depth", stationary.motion[2], 4);
    probe.expect("unmodified HDR radiance", stationary.color[2], 4);

    State current;
    current.model = offset(.5f, -.25f, 0);
    // At d=4 and 90 degrees, half of the NDC displacement gives delta/(2*4) UV.
    const auto rigid = probe.pair(plane, {}, current);
    probe.expect("rigid x UV", rigid.motion[0], .0625);
    probe.expect("rigid y UV", rigid.motion[1], -.03125);
    probe.expect("rigid validity", rigid.motion[3], 1);

    State previous;
    previous.model = glm::rotate(identity, glm::radians(90.f), {0,0,1});
    const auto turn = probe.pair(plane, previous, {}, center + 13, center);
    probe.expect("rotation x UV", turn.motion[0], 13. / side);
    probe.expect("rotation y UV", turn.motion[1], -13. / side);

    current = {};
    current.view = offset(-.5f, .25f, 0);
    const auto strafe = probe.pair(plane, {}, current);
    probe.expect("camera strafe x", strafe.motion[0], -.0625);
    probe.expect("camera strafe y", strafe.motion[1], .03125);

    // Screen center has barycentric weights (1/4,1/4,1/2). The plane-ray
    // intersection depth is 1/(1/4/2+1/4/4+1/2/8)=4 m. In the former camera
    // the same point was at (-.5,0,-5). The corresponding motion is +.05 UV.
    previous = {};
    previous.view = offset(-.5f, 0, -1);
    previous.nearPlane = 2;
    previous.farPlane = 10;
    current = {};
    current.farPlane = 9;
    const auto dolly = probe.pair(slope, previous, current);
    probe.expect("perspective x", dolly.motion[0], .05);
    probe.expect("dolly current depth", dolly.currentDepth, 4);
    probe.expect("dolly expected old depth", dolly.motion[2], 5);
    probe.expect("changing near far validity", dolly.motion[3], 1);

    // Change focal length continuously around the same centre. At the sampled
    // point the old focal length was tan(30°) times the new one.
    current.fovDegrees = 60;
    const auto zoom = probe.pair(plane, {}, current, center + 9, center);
    probe.expect("continuous FOV zoom", zoom.motion[0], 9. / side * (1 - std::tan(std::acos(-1.)/6)));
    probe.expect("continuous FOV validity", zoom.motion[3], 1);

    previous = {};
    previous.model = offset(0, 0, 6);
    const auto behind = probe.pair(plane, previous);
    probe.expect("behind camera current coverage", behind.currentDepth, 4);
    probe.expect("previous w negative", behind.motion[3], 0);
    previous.model = offset(12, 0, 0);
    probe.expect("previous x outside", probe.pair(plane, previous).motion[3], 0);
    previous.model = offset(0, 0, -20);
    probe.expect("previous far outside", probe.pair(plane, previous).motion[3], 0);
    current = {};
    current.id = 45;
    probe.expect("new identity", probe.pair(plane, {}, current).motion[3], 0);
    const auto background = probe.pair(plane, {}, {}, 1, 1);
    probe.expect("background validity", background.motion[3], 0);
    probe.expect("background raw depth", background.currentDepth, 0);

    std::cout << "T1 numerical motion assertions=" << probe.assertions << std::endl;
}

namespace {
struct Resolved {
    std::array<float,4> color{};
    GLubyte reason{};
};

Resolved resolvedPixel(const HdrTarget& target, int x = center, int y = center) {
    Resolved value;
    target.bindResolve();
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glReadPixels(x, y, 1, 1, GL_RGBA, GL_FLOAT, value.color.data());
    glReadBuffer(GL_COLOR_ATTACHMENT1);
    glReadPixels(x, y, 1, 1, GL_RED, GL_UNSIGNED_BYTE, &value.reason);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    return value;
}

void clearRadiance(std::array<float,4> radiance) {
    glClearBufferfv(GL_COLOR, 0, radiance.data());
}

// Fill only color in the raw image. Geometry validity, velocity and depth remain
// the actual FBO results of rasterizing the sheet with MaterialProgram.
void writeRadianceRamp(const HdrTarget& target, glm::vec2 jitterPx) {
    std::array<float,side*side> image{};
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x)
            image[y * side + x] = 24.f + .25f * (x - center - jitterPx.x)
                                       + .5f * (y - center - jitterPx.y);
    glBindTexture(GL_TEXTURE_2D, target.color());
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, side, side, GL_RED, GL_FLOAT, image.data());
    glBindTexture(GL_TEXTURE_2D, 0);
}
} // namespace

void verifyTemporalResolve(const std::filesystem::path& assets) {
    Probe probe(assets, true);
    TemporalResolver resolver(assets / "shaders");
    const auto slope = sheet(true);
    const auto plane = sheet(false);

    // At this triangle's center 1/d = 1/4 - (ndc.x + ndc.y)/4.
    // A displaced triangle changes the depth seen by this *fixed* raw pixel.
    for (const auto& j : {glm::vec2{.375f,0}, glm::vec2{0,-.25f}}) {
        State state;
        state.jitter = j / float(side);
        const auto raw = probe.pair(slope, {}, state);
        const double measured = (1. / raw.currentDepth - .25) * 2 * side;
        probe.expect(j.x ? "raster jitter X pixels" : "raster jitter Y pixels", measured, j.x+j.y, .009);
        probe.expect("jitter static x UV", raw.motion[0], 0);
        probe.expect("jitter static y UV", raw.motion[1], 0);
        probe.expect("jittered geometry valid", raw.motion[3], 1);
    }

    TemporalFrame frame;
    auto resolve = [&](float weight) {
        resolver.draw(probe.target, frame, weight, false);
        const auto pixel = resolvedPixel(probe.target);
        probe.target.commitHistory();
        frame.commit();
        return pixel;
    };

    State state;
    for (auto jitter : {glm::vec2{0,-1.f/6}, glm::vec2{-.25f,1.f/6}}) {
        state.jitter = jitter / float(side);
        probe.draw(plane, frame, state, true);
        writeRadianceRamp(probe.target, jitter);
        const auto pixel = resolve(.75f);
        probe.expect("canonical center on phase-shifted radiance ramp", pixel.color[0], 24., .0002);
        probe.expect("ramp reset reason", pixel.reason, 1);
    }

    state = {};
    probe.draw(plane, frame, state, true);
    clearRadiance({100000,5,4,1});
    const auto first = resolve(.75f);
    probe.expect("first RGBA32F peak", first.color[0], 100000, .02);
    probe.expect("first current", first.color[1], 5);
    probe.expect("first reason", first.reason, 1);

    probe.draw(plane, frame, state, false);
    clearRadiance({100000,9,4,1});
    const auto mixed = resolve(.75f);
    probe.expect("history linear HDR peak", mixed.color[0], 100000, .02);
    probe.expect("color impulse with 75 percent history", mixed.color[1], 6);
    probe.expect("constant range", mixed.color[2], 4);
    probe.expect("accepted reason", mixed.reason, 0);

    probe.draw(plane, frame, state, true);
    clearRadiance({7,2,4,1});
    const auto reset = resolve(.75f);
    probe.expect("reset removes old high HDR", reset.color[0], 7);
    probe.expect("reset current only", reset.color[1], 2);
    probe.expect("reset reason", reset.reason, 1);
    std::cout << "T2 numerical resolve assertions=" << probe.assertions << std::endl;
}


void verifyTemporalReprojection(const std::filesystem::path& assets) {
    Probe probe(assets, true);
    probe.stage = "T3";
    TemporalResolver resolver(assets / "shaders");
    TemporalFrame frame;
    const auto plane = sheet(false);

    auto foreground = [&](float cx) {
        // The near square spans 0.90 m at z=-2; the far sheet spans 6 m at z=-4.
        const auto model = glm::scale(offset(cx, 0, 2), {.15f,.15f,1});
        probe.material.transform(model, glm::mat3(1), &frame, 43);
        probe.material.factors(glm::vec4(1), {0,1,1,1}, {10,20,30}, 0);
        plane.draw();
    };
    auto resolve = [&] { resolver.draw(probe.target, frame, .75f, false); };
    auto commit = [&] { probe.target.commitHistory(); frame.commit(); };

    State previous;
    previous.view = offset(0,0,-1);
    previous.nearPlane = 2;
    previous.farPlane = 10;
    probe.draw(plane, frame, previous, true);
    clearRadiance({8,8,8,1});
    resolve();
    commit();

    State current;
    current.farPlane = 9;
    probe.draw(plane, frame, current, false);
    auto raw = readPixel(probe.target, center, center);
    probe.expect("dolly expected old depth", raw.motion[2], 5);
    probe.expect("dolly actual current depth", raw.currentDepth, 4);
    resolve();
    auto result = resolvedPixel(probe.target);
    probe.expect("dolly accepted", result.reason, 0);
    probe.expect("dolly mixes prior radiance", result.color[0], 6.5);
    commit();

    probe.draw(plane, frame, {}, true);
    foreground(0);
    probe.expect("previous occluder raw depth", readPixel(probe.target, center, center).currentDepth, 2);
    resolve();
    commit();
    probe.draw(plane, frame, {}, false);
    foreground(1);
    probe.expect("newly exposed far depth", readPixel(probe.target, center, center).currentDepth, 4);
    resolve();
    result = resolvedPixel(probe.target);
    probe.expect("newly exposed depth rejection", result.reason, 4);
    probe.expect("newly exposed current radiance", result.color[0], 2);
    probe.expect("uncovered stationary region accepted", resolvedPixel(probe.target, center-15, center).reason, 0);
    probe.expect("moving foreground accepted", resolvedPixel(probe.target, center+16, center).reason, 0);
    probe.expect("background rejects", resolvedPixel(probe.target, 1, 1).reason, 2);
    // Observe the same completed scene in all three diagnostic presentations.
    // Its newly exposed sheet has valid motion AND mismatched previous depth.
    const Presenter presenter(assets / "shaders");
    const auto expectPreview = [&](const char* label, int x, std::array<int, 3> expected) {
        std::array<GLubyte, 4> pixel{};
        glReadBuffer(GL_BACK);
        glReadPixels(x, center, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel.data());
        for (std::size_t c = 0; c < expected.size(); ++c)
            probe.expect(label, pixel[c], expected[c], 2);
    };
    presenter.drawMotion(probe.target, false);
    expectPreview("exposed stationary velocity RGB", center, {128, 128, 128});
    expectPreview("rightward foreground velocity RGB", center+16, {255, 128, 128});
    presenter.drawMotion(probe.target, true);
    expectPreview("exposed valid motion RGB", center, {26, 217, 46});
    resolver.drawReasons(probe.target);
    expectPreview("exposed depth rejection RGB", center, {237, 51, 51});
    commit();

    // Place the previous near sheet's right edge exactly at raw x=33.0 px,
    // between texel 32 and 33. At distance 2 the pinhole focal length is
    // 32.5 px, and x=32.5 is the principal point. The +.375 px phase
    // leaves .125 px of physical displacement to put the edge at 33.0.
    constexpr glm::vec2 oldJitter{.375f, -1.f/6};
    constexpr glm::vec2 newJitter{-.375f, 1.f/6};
    previous = {};
    previous.jitter = oldJitter / float(side);
    probe.draw(plane, frame, previous, true);
    foreground(.125f * 2.f / 32.5f - .45f);
    probe.expect("prior depth at canonical texel", readPixel(probe.target, center, center).currentDepth, 2);
    probe.expect("prior depth at phased texel", readPixel(probe.target, center+1, center).currentDepth, 4);
    writeRadianceRamp(probe.target, oldJitter);
    resolve();
    probe.expect("prior canonical ramp center", resolvedPixel(probe.target).color[0], 24);
    commit();

    current = {};
    current.jitter = newJitter / float(side);
    probe.draw(plane, frame, current, false);
    foreground(1);
    clearRadiance({8,8,8,1});
    resolve();
    result = resolvedPixel(probe.target);
    // Color comes from previous canonical (32.5,32.5). For this sample
    // raw depth comes from x=33.25 in texel 33. The other depth is 2 m.
    probe.expect("phased raw depth accepted", result.reason, 0);
    probe.expect("history reads canonical ramp", result.color[0], 20, .0003);
    commit();

    current.view = offset(1,0,0);
    probe.draw(plane, frame, current, true);
    resolve();
    result = resolvedPixel(probe.target);
    probe.expect("camera cut resets", result.reason, 1);
    probe.expect("camera cut current radiance", result.color[0], 2);
    std::cout << "T3 numerical reprojection assertions=" << probe.assertions << std::endl;
}


void verifyTemporalClip(const std::filesystem::path& assets) {
    Probe probe(assets, true);
    probe.stage = "T4";
    TemporalResolver resolver(assets / "shaders");
    TemporalFrame frame;
    const auto plane = sheet(false);
    State full;
    full.model = glm::scale(identity, {2.f,2.f,1.f});

    auto seed = [&](std::array<float,4> color) {
        probe.draw(plane, frame, full, true);
        clearRadiance(color);
        resolver.draw(probe.target, frame, .75f, true);
        probe.target.commitHistory();
        frame.commit();
        probe.draw(plane, frame, full, false);
    };
    auto patch = [&](int x, int y, std::array<float,4> color) {
        glBindTexture(GL_TEXTURE_2D, probe.target.color());
        glTexSubImage2D(GL_TEXTURE_2D, 0, x, y, 1, 1, GL_RGBA, GL_FLOAT, color.data());
        glBindTexture(GL_TEXTURE_2D, 0);
    };

    seed({100000,1,40,1});
    clearRadiance({100000,10,4,1});
    patch(center-1, center+1, {99995,9,2,1});
    patch(center+1, center-1, {100005,20,6,1});

    // Both resolves use the same previous frame, input samples, depth and motion.
    // The second draw overwrites the uncommitted *destination*, never the source.
    resolver.draw(probe.target, frame, .75f, false);
    auto result = resolvedPixel(probe.target);
    probe.expect("unclipped green", result.color[1], 3.25);
    probe.expect("unclipped blue", result.color[2], 31);
    resolver.draw(probe.target, frame, .75f, true);
    result = resolvedPixel(probe.target);
    probe.expect("clipped accepted", result.reason, 0);
    probe.expect("strong HDR red retained", result.color[0], 100000, .02);
    probe.expect("independent green lower bound", result.color[1], 9.25);
    probe.expect("independent blue upper bound", result.color[2], 5.5);

    seed({500000,20,18,1});
    clearRadiance({70000,-.25f,.75f,1});
    // An opposite-corner outlier must not enter the lower-left 3x3 box.
    patch(side-1, side-1, {500000,20,18,1});
    resolver.draw(probe.target, frame, .75f, true);
    result = resolvedPixel(probe.target, 0, 0);
    probe.expect("edge accepted", result.reason, 0);
    probe.expect("edge constant HDR above half", result.color[0], 70000, .02);
    probe.expect("signed zero-range green", result.color[1], -.25);
    probe.expect("zero-range blue", result.color[2], .75);
    std::cout << "T4 numerical clip assertions=" << probe.assertions << std::endl;
}


namespace {

struct TargetNames {
    std::array<GLuint, 7> textures;
    std::array<GLuint, 3> fbos;
    GLuint depth;
    bool operator==(const TargetNames&) const = default;
};

TargetNames trackTargets(HdrTarget& t) {
    TargetNames names{{t.color(), t.motion(), t.linearDepth(), t.previousDepth(),
                       t.historyColor(), t.resolvedColor(), t.reasonTexture()}, {t.framebuffer(),0,0}, t.depth()};
    for (int i=1; i<=2; ++i) {
        t.bindResolve();
        GLint fbo{};
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &fbo);
        names.fbos[i] = static_cast<GLuint>(fbo);
        t.commitHistory();
    }
    return names;
}

bool allReleased(const TargetNames& names) {
    return std::none_of(names.textures.begin(), names.textures.end(), [](GLuint id){ return glIsTexture(id); }) &&
           std::none_of(names.fbos.begin(), names.fbos.end(), [](GLuint id){ return glIsFramebuffer(id); }) &&
           !glIsRenderbuffer(names.depth);
}

// Fail late, while allocating the candidate's R8 reason texture. Every earlier
// attachment uses the real GL function. GL_ARRAY_BUFFER is invalid for TexImage2D.
struct BadReasonAllocation {
    static inline PFNGLTEXIMAGE2DPROC real{};
    static inline GLint texture{}, fbo{};
    static void GLAD_API_PTR allocate(GLenum target, GLint level, GLint format, GLsizei w, GLsizei h,
                                      GLint border, GLenum channels, GLenum type, const void* data) {
        if (format == GL_R8) {
            glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &fbo);
            target = GL_ARRAY_BUFFER;
        }
        real(target, level, format, w, h, border, channels, type, data);
    }
    BadReasonAllocation() {
        texture = fbo = 0;
        real = glTexImage2D;
        glTexImage2D = allocate;
    }
    ~BadReasonAllocation() { glTexImage2D = real; }
};

class ShaderVariant {
public:
    ShaderVariant() {
        std::random_device random;
        const auto temp = std::filesystem::temp_directory_path();
        do { path_ = temp / ("RenderLab-T5-" + std::to_string(random())); }
        while (!std::filesystem::create_directory(path_));
    }
    ~ShaderVariant() { std::error_code ignored; std::filesystem::remove_all(path_, ignored); }
    ShaderVariant(const ShaderVariant&) = delete;
    ShaderVariant& operator=(const ShaderVariant&) = delete;
    const std::filesystem::path& path() const { return path_; }
private:
    std::filesystem::path path_;
};

// Trace only names created by the failed constructor; both shader stages and
// both programs are still real driver objects. Restore the loader before retry.
struct ProgramNames {
    static inline PFNGLCREATEPROGRAMPROC createProgram{};
    static inline PFNGLCREATESHADERPROC createShader{};
    static inline std::vector<GLuint> programs, shaders;
    static GLuint GLAD_API_PTR program() {
        const auto id = createProgram();
        programs.push_back(id);
        return id;
    }
    static GLuint GLAD_API_PTR shader(GLenum kind) {
        const auto id = createShader(kind);
        shaders.push_back(id);
        return id;
    }
    ProgramNames() {
        programs.clear(); shaders.clear();
        createProgram = glCreateProgram; createShader = glCreateShader;
        glCreateProgram = program; glCreateShader = shader;
    }
    ~ProgramNames() { glCreateProgram = createProgram; glCreateShader = createShader; }
};
} // namespace

void verifyTemporalTargets(const std::filesystem::path& assets) {
    HdrTarget target;
    int assertions = 0;
    auto require = [&](bool pass, const char* description) {
        if (!pass) throw std::runtime_error(std::string("T5 temporal ownership: ") + description);
        ++assertions;
    };
    target.resize(31, 23, GL_RGBA32F, true, true);
    const auto original = trackTargets(target);
    require(target.attachmentBytes() == 31u*23*77, "combined 32F resident bytes");
    target.resize(31, 23, GL_RGBA32F, true, true);
    require(trackTargets(target) == original, "same-size reuse includes both ping-pong pairs");
    bool rejected = false;
    try { target.resize(2048,2048,GL_RGBA32F,true,true); }
    catch (const std::runtime_error& error) {
        rejected = std::string_view(error.what()).find("256 MiB") != std::string_view::npos;
    }
    require(rejected && trackTargets(target) == original && target.width() == 31,
            "aggregate budget preserves valid candidates");
    target.begin();
    require(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, "draw after failed resize");
    rejected = false;
    {
        BadReasonAllocation fault;
        try { target.resize(33, 25, GL_RGBA32F, true, true); }
        catch (const std::runtime_error& error) {
            rejected = std::string_view(error.what()).find("0x500") != std::string_view::npos;
            std::cout << "T5 rejected real invalid-enum allocation: " << error.what() << '\n';
        }
    }
    require(rejected && BadReasonAllocation::texture && BadReasonAllocation::fbo,
            "driver allocation failure includes GL_INVALID_ENUM");
    require(glGetError() == GL_NO_ERROR && !glIsTexture(BadReasonAllocation::texture) &&
            !glIsFramebuffer(BadReasonAllocation::fbo), "failed candidate and driver error flags both cleared");
    require(trackTargets(target) == original && target.width() == 31, "late failure preserved full old target");
    target.begin();
    clearRadiance({3,5,7,1});
    const auto retained = readPixel(target, 2, 2);
    require(retained.color[2] == 7 && glGetError() == GL_NO_ERROR, "retained target drawable after invalid enum");
    target.resize(35, 27, GL_RGBA16F, true, true);
    const auto newer = trackTargets(target);
    require(allReleased(original) && target.attachmentBytes() == 35u*27*53, "release replaced 32F storage");
    HdrTarget moved(std::move(target));
    require(!target.hasHistory() && trackTargets(moved) == newer, "move complete temporal storage");
    target.resize(5,9,GL_RGBA32F,true,true);
    const auto replaced = trackTargets(target);
    target = std::move(moved);
    require(allReleased(replaced) && !moved.motion() && trackTargets(target) == newer, "move assignment ownership");
    target.resize(0, 27);
    require(!target.hasHistory() && target.attachmentBytes() == 0 && allReleased(newer), "zero-size releases history");

    const auto shaderDir = assets / "shaders";
    ShaderVariant variant;
    for (const auto* name : {"present.vert", "temporal_resolve.frag"})
        std::filesystem::copy_file(shaderDir / name, variant.path() / name);
    {
        std::ofstream bad(variant.path() / "temporal_reasons.frag");
        bad.exceptions(std::ios::badbit | std::ios::failbit);
        bad << "#version 410 core\n#error T5_temporary_fault\n";
    }
    rejected = false;
    {
        ProgramNames trace;
        try { TemporalResolver broken(variant.path()); }
        catch (const std::runtime_error& error) {
            const std::string_view message(error.what());
            rejected = message.starts_with("Shader compilation failed:") && message.ends_with("temporal_reasons.frag");
        }
    }
    require(rejected && ProgramNames::programs.size()==2 && ProgramNames::shaders.size()==4,
            "real compiler rejected second fragment stage");
    require(std::none_of(ProgramNames::programs.begin(), ProgramNames::programs.end(),
                         [](GLuint id){ return glIsProgram(id); }) &&
            std::none_of(ProgramNames::shaders.begin(), ProgramNames::shaders.end(),
                         [](GLuint id){ return glIsShader(id); }), "failed resolver released both programs and shader names");

    Probe recovered(assets, true);
    TemporalResolver resolver(shaderDir);
    TemporalFrame frame;
    const auto plane = sheet(false);
    recovered.draw(plane, frame, {}, true);
    resolver.draw(recovered.target, frame, .9f, true);
    const auto actual = resolvedPixel(recovered.target);
    require(actual.reason == 1 && std::abs(actual.color[2]-4.f) < .00003f && glGetError()==GL_NO_ERROR,
            "first-frame resolve after failure");
    std::cout << "T5 temporal target assertions=" << assertions << std::endl;
}

} // namespace renderlab
