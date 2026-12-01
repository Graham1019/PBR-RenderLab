#include "hdr_smoke.hpp"
#include "hdr.hpp"

#include <array>
#include <iostream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>

namespace renderlab {
namespace {

GLint state(GLenum key) {
    GLint result{};
    glGetIntegerv(key, &result);
    return result;
}

struct Names {
    GLuint fbo, color, depth;
    bool live() const { return glIsFramebuffer(fbo) && glIsTexture(color) && glIsRenderbuffer(depth); }
    bool released() const { return !glIsFramebuffer(fbo) && !glIsTexture(color) && !glIsRenderbuffer(depth); }
};
Names names(const HdrTarget& target) { return {target.framebuffer(), target.color(), target.depth()}; }

// Fault is limited to this thread's single resize call. The real GPU still creates
// all three names, but its real completeness check sees depth without storage.
struct MissingDepth {
    PFNGLRENDERBUFFERSTORAGEPROC previous = glRenderbufferStorage;
    static inline Names allocated{};
    static void GLAD_API_PTR omit(GLenum, GLenum, GLsizei, GLsizei) {
        allocated = {static_cast<GLuint>(state(GL_DRAW_FRAMEBUFFER_BINDING)),
                     static_cast<GLuint>(state(GL_TEXTURE_BINDING_2D)),
                     static_cast<GLuint>(state(GL_RENDERBUFFER_BINDING))};
    }
    MissingDepth() { glRenderbufferStorage = omit; }
    ~MissingDepth() { glRenderbufferStorage = previous; }
};

// Inspect the actual full-screen submission before forwarding it to the driver.
struct PresentationTrace {
    static inline PFNGLDRAWARRAYSPROC draw{};
    static inline GLuint sampled{};
    static inline bool safe{};
    static void GLAD_API_PTR inspect(GLenum mode, GLint first, GLsizei count) {
        safe = !state(GL_DRAW_FRAMEBUFFER_BINDING) && !state(GL_READ_FRAMEBUFFER_BINDING) &&
               state(GL_TEXTURE_BINDING_2D) == GLint(sampled) && state(GL_ACTIVE_TEXTURE) == GL_TEXTURE0 &&
               !glIsEnabled(GL_FRAMEBUFFER_SRGB) && !state(GL_DEPTH_WRITEMASK);
        draw(mode, first, count);
    }
    explicit PresentationTrace(GLuint texture) {
        sampled = texture;
        safe = false;
        draw = glDrawArrays;
        glDrawArrays = inspect;
    }
    ~PresentationTrace() { glDrawArrays = draw; }
};

bool viewportIs(int w, int h) {
    std::array<GLint,4> viewport{};
    glGetIntegerv(GL_VIEWPORT, viewport.data());
    return viewport == std::array<GLint,4>{0,0,w,h};
}
} // namespace

void verifyHdrOwnership(const Presenter& presenter) {
    static_assert(!std::is_copy_constructible_v<HdrTarget> && !std::is_copy_assignable_v<HdrTarget>);
    static_assert(std::is_nothrow_move_constructible_v<HdrTarget> && std::is_nothrow_move_assignable_v<HdrTarget>);
    int count = 0;
    auto require = [&](bool ok, const char* label) {
        if (!ok) throw std::runtime_error(std::string("HDR resource/state regression: ") + label);
        ++count;
    };
    Names final{};
    {
        HdrTarget target;
        target.resize(19, 17);
        const auto first = names(target);
        require(first.live(), "three live handles");
        target.begin();
        require(viewportIs(19,17) && glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE,
                "HDR viewport and completeness");
        require(state(GL_DRAW_FRAMEBUFFER_BINDING) == GLint(first.fbo) &&
                state(GL_READ_BUFFER) == GL_COLOR_ATTACHMENT0 && state(GL_DRAW_BUFFER) == GL_COLOR_ATTACHMENT0,
                "lighting attachment routing");
        require(glIsEnabled(GL_DEPTH_TEST) && state(GL_DEPTH_WRITEMASK) && glIsEnabled(GL_CULL_FACE) &&
                state(GL_FRONT_FACE) == GL_CCW && state(GL_CULL_FACE_MODE) == GL_BACK &&
                !glIsEnabled(GL_FRAMEBUFFER_SRGB) && !glIsEnabled(GL_BLEND), "lighting raster state");
        target.resize(19, 17);
        require(target.framebuffer() == first.fbo && target.color() == first.color && target.depth() == first.depth,
                "same-size reuse");
        bool rejected = false;
        {
            MissingDepth fault;
            try { target.resize(27, 27); }
            catch (const std::runtime_error& e) {
                rejected = std::string(e.what()).find("Incomplete HDR framebuffer") != std::string::npos;
            }
        }
        require(rejected, "driver rejected partial allocation");
        const auto failed = MissingDepth::allocated;
        require(failed.fbo && failed.color && failed.depth && failed.released(), "failure cleanup");
        require(first.live() && target.width() == 19 && target.framebuffer() == first.fbo &&
                state(GL_DRAW_FRAMEBUFFER_BINDING) == GLint(first.fbo) && state(GL_READ_FRAMEBUFFER_BINDING) == GLint(first.fbo),
                "failure preserved old storage and bindings");

        target.resize(23, 21, GL_RGBA32F);
        require(first.released() && names(target).live(), "resize replaced every object");
        require(!state(GL_READ_FRAMEBUFFER_BINDING) && !state(GL_DRAW_FRAMEBUFFER_BINDING),
                "deleted bound target detached");
        const auto second = names(target);
        HdrTarget moved(std::move(target));
        require(!target.framebuffer() && moved.framebuffer() == second.fbo, "move constructor");
        auto& self = moved;
        moved = std::move(self);
        require(second.live() && moved.framebuffer() == second.fbo, "self move");
        target.resize(3, 3);
        const auto replaced = names(target);
        target = std::move(moved);
        require(replaced.released() && !moved.color() && second.live(), "move assignment");
        bool invalid = false, overBudget = false;
        try { target.resize(-1, 12); } catch (const std::invalid_argument&) { invalid = true; }
        try { target.resize(32768, 32768); } catch (const std::runtime_error&) { overBudget = true; }
        require(invalid && overBudget && second.live(), "invalid size and budget");
        target.resize(0, 21);
        target.resize(0, 0);
        require(!target.width() && !target.framebuffer() && second.released(), "zero-size suspension");
        bool empty = false;
        try { target.begin(); } catch (const std::logic_error&) { empty = true; }
        require(empty, "zero-size blocks drawing");
        target.resize(11, 13);
        final = names(target);
        target.begin();
        {
            PresentationTrace trace(target.color());
            presenter.draw(target, 13, 11, 0);
            require(trace.safe, "draw-time sampled texture is separate from write framebuffer");
        }
        require(viewportIs(13,11) && !state(GL_DRAW_FRAMEBUFFER_BINDING) && !state(GL_READ_FRAMEBUFFER_BINDING) &&
                state(GL_DRAW_BUFFER) == GL_BACK, "presentation viewport and framebuffer");
        require(!glIsEnabled(GL_DEPTH_TEST) && !state(GL_DEPTH_WRITEMASK) && !glIsEnabled(GL_CULL_FACE) &&
                !glIsEnabled(GL_BLEND) && !glIsEnabled(GL_FRAMEBUFFER_SRGB), "presentation raster state");
        require(!state(GL_TEXTURE_BINDING_2D) && state(GL_ACTIVE_TEXTURE) == GL_TEXTURE0,
                "sampled texture unbound before geometry");
        GLint bits{}, encoding{}, type{};
        glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_BACK_LEFT, GL_FRAMEBUFFER_ATTACHMENT_RED_SIZE, &bits);
        glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_BACK_LEFT, GL_FRAMEBUFFER_ATTACHMENT_COLOR_ENCODING, &encoding);
        glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_BACK_LEFT, GL_FRAMEBUFFER_ATTACHMENT_COMPONENT_TYPE, &type);
        require(bits >= 8 && (encoding == GL_LINEAR || encoding == GL_SRGB) && type == GL_UNSIGNED_NORMALIZED,
                "default back-buffer storage");
        std::cout << "default back redBits=" << bits << " encoding=" << (encoding == GL_LINEAR ? "linear" : "sRGB")
                  << " component=UNORM GL_FRAMEBUFFER_SRGB=off\n";
    }
    require(final.released() && glGetError() == GL_NO_ERROR, "destruction");
    std::cout << "M3 HDR resource/state assertions=" << count << " PASS\n";
}

} // namespace renderlab
