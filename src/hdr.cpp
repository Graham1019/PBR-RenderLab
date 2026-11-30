#include "hdr.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <sstream>
#include <stdexcept>

namespace renderlab {
namespace {
GLint integer(GLenum key) {
    GLint value{};
    glGetIntegerv(key, &value);
    return value;
}

// glTexImage2D with a null pointer must not read from a bound unpack buffer.
struct AllocationBindings {
    GLint draw = integer(GL_DRAW_FRAMEBUFFER_BINDING), read = integer(GL_READ_FRAMEBUFFER_BINDING);
    GLint texture = integer(GL_TEXTURE_BINDING_2D), depth = integer(GL_RENDERBUFFER_BINDING);
    GLint unpack = integer(GL_PIXEL_UNPACK_BUFFER_BINDING);
    ~AllocationBindings() {
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpack);
        glBindTexture(GL_TEXTURE_2D, texture);
        glBindRenderbuffer(GL_RENDERBUFFER, depth);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, read);
    }
};

GLint level(GLenum property) {
    GLint value{};
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, property, &value);
    return value;
}
GLint renderbuffer(GLenum property) {
    GLint value{};
    glGetRenderbufferParameteriv(GL_RENDERBUFFER, property, &value);
    return value;
}
GLint attachment(GLenum slot, GLenum property) {
    GLint value{};
    glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, slot, property, &value);
    return value;
}
} // namespace

struct HdrTarget::Storage {
    GLuint fbo{}, color{}, depth{};
    int width{}, height{}, depthBits{};
    GLenum format{};
    ~Storage() {
        if (fbo) glDeleteFramebuffers(1, &fbo);
        if (depth) glDeleteRenderbuffers(1, &depth);
        if (color) glDeleteTextures(1, &color);
    }
};

HdrTarget::HdrTarget() = default;
HdrTarget::~HdrTarget() = default;
HdrTarget::HdrTarget(HdrTarget&&) noexcept = default;
HdrTarget& HdrTarget::operator=(HdrTarget&& other) noexcept {
    if (this != &other) storage_ = std::move(other.storage_);
    return *this;
}
int HdrTarget::width() const { return storage_ ? storage_->width : 0; }
int HdrTarget::height() const { return storage_ ? storage_->height : 0; }
GLenum HdrTarget::format() const { return storage_ ? storage_->format : GL_NONE; }
int HdrTarget::depthBits() const { return storage_ ? storage_->depthBits : 0; }
GLuint HdrTarget::framebuffer() const { return storage_ ? storage_->fbo : 0; }
GLuint HdrTarget::color() const { return storage_ ? storage_->color : 0; }
GLuint HdrTarget::depth() const { return storage_ ? storage_->depth : 0; }

void HdrTarget::resize(int w, int h, GLenum fmt) {
    if (w < 0 || h < 0 || (fmt != GL_RGBA16F && fmt != GL_RGBA32F))
        throw std::invalid_argument("Invalid HDR target dimensions or format");
    if (!w || !h) {
        storage_.reset();
        return;
    }
    if (w == width() && h == height() && fmt == format()) return;
    const int limit = std::min(integer(GL_MAX_TEXTURE_SIZE), integer(GL_MAX_RENDERBUFFER_SIZE));
    constexpr std::uint64_t budget = 256ull * 1024 * 1024;
    const auto bytesPerPixel = fmt == GL_RGBA16F ? 12u : 20u; // Includes 4 bytes for depth24.
    if (w > limit || h > limit || std::uint64_t(w) * h > budget / bytesPerPixel)
        throw std::runtime_error("HDR dimensions exceed device limits or 256 MiB attachment budget");

    auto next = std::make_unique<Storage>();
    {
        AllocationBindings previous;
        glGenFramebuffers(1, &next->fbo);
        glGenTextures(1, &next->color);
        glGenRenderbuffers(1, &next->depth);
        if (!next->fbo || !next->color || !next->depth) throw std::runtime_error("HDR object allocation failed");
        glBindFramebuffer(GL_FRAMEBUFFER, next->fbo);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        glBindTexture(GL_TEXTURE_2D, next->color);
        glTexImage2D(GL_TEXTURE_2D, 0, fmt, w, h, 0, GL_RGBA, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, next->color, 0);
        glBindRenderbuffer(GL_RENDERBUFFER, next->depth);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, next->depth);
        glDrawBuffer(GL_COLOR_ATTACHMENT0);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        const auto status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        if (status != GL_FRAMEBUFFER_COMPLETE) {
            std::ostringstream message;
            message << "Incomplete HDR framebuffer " << w << 'x' << h << " status=0x" << std::hex << status;
            throw std::runtime_error(message.str());
        }
        next->width = level(GL_TEXTURE_WIDTH);
        next->height = level(GL_TEXTURE_HEIGHT);
        next->format = static_cast<GLenum>(level(GL_TEXTURE_INTERNAL_FORMAT));
        const int depthWidth = renderbuffer(GL_RENDERBUFFER_WIDTH), depthHeight = renderbuffer(GL_RENDERBUFFER_HEIGHT);
        const int depthFormat = renderbuffer(GL_RENDERBUFFER_INTERNAL_FORMAT), samples = renderbuffer(GL_RENDERBUFFER_SAMPLES);
        const int type = attachment(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_COMPONENT_TYPE);
        const int encoding = attachment(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_COLOR_ENCODING);
        const int depthBits = next->depthBits = attachment(GL_DEPTH_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_DEPTH_SIZE);
        const int read = integer(GL_READ_BUFFER), draw = integer(GL_DRAW_BUFFER);
        const GLenum error = glGetError();
        if (next->width != w || next->height != h || next->format != fmt ||
            depthWidth != w || depthHeight != h || (depthFormat != GL_DEPTH_COMPONENT24 && depthFormat != GL_DEPTH_COMPONENT32 &&
             depthFormat != GL_DEPTH_COMPONENT32F) || samples != 0 ||
            type != GL_FLOAT || encoding != GL_LINEAR || depthBits < 24 ||
            read != GL_COLOR_ATTACHMENT0 || draw != GL_COLOR_ATTACHMENT0 || error != GL_NO_ERROR) {
            std::ostringstream message;
            message << "HDR attachment mismatch: color=" << next->width << 'x' << next->height
                    << " depth=" << depthWidth << 'x' << depthHeight << " bits=" << depthBits << " samples=" << samples
                    << std::hex << " colorFmt=" << next->format << " depthFmt=" << depthFormat << " type=" << type
                    << " encoding=" << encoding << " read=" << read << " draw=" << draw << " error=" << error;
            throw std::runtime_error(message.str());
        }
    }
    storage_ = std::move(next);
}

void HdrTarget::begin() const {
    if (!storage_) throw std::logic_error("Empty HDR framebuffer");
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer());
    glViewport(0, 0, width(), height());
    glDisable(GL_FRAMEBUFFER_SRGB);
    glDisable(GL_BLEND);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
    glDepthRange(0, 1);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    glClearDepth(1);
    glClearColor(0.018f, 0.023f, 0.032f, 1); // Background only; lighting never samples this buffer.
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void HdrTarget::bindRead() const {
    if (!storage_) throw std::logic_error("Empty HDR framebuffer");
    glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer());
    glReadBuffer(GL_COLOR_ATTACHMENT0);
}

Presenter::Presenter(const std::filesystem::path& dir)
    : program_(dir / "present.vert", dir / "present.frag"),
      exposure_(program_.required("uEV")), clamp_(program_.required("uClamp")) {
    program_.set(program_.required("uHDR"), 0);
}

void Presenter::draw(const HdrTarget& target, int w, int h, float ev, bool clampMode) const {
    if (!target.color() || w <= 0 || h <= 0 || !(ev >= -4 && ev <= 4))
        throw std::invalid_argument("Presentation requires allocated HDR, positive dimensions and EV in [-4,4]");
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDrawBuffer(GL_BACK);
    glViewport(0, 0, w, h);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_FRAMEBUFFER_SRGB);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, target.color());
    program_.use();
    program_.set(exposure_, ev);
    program_.set(clamp_, static_cast<int>(clampMode));
    triangle_.bind();
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glUseProgram(0);
    glBindTexture(GL_TEXTURE_2D, 0);
}
} // namespace renderlab
