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

void attachTexture(GLuint& name, GLenum slot, GLenum format, int w, int h, GLint filter = GL_NEAREST) {
    glGenTextures(1, &name);
    if (!name) throw std::runtime_error("HDR texture allocation failed");
    glBindTexture(GL_TEXTURE_2D, name);
    const GLenum channels = format == GL_R32F || format == GL_R8 ? GL_RED : GL_RGBA;
    const bool normalized = format == GL_R8 || format == GL_RGBA8;
    const GLenum dataType = normalized ? GL_UNSIGNED_BYTE : GL_FLOAT;
    glTexImage2D(GL_TEXTURE_2D, 0, format, w, h, 0, channels, dataType, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glFramebufferTexture2D(GL_FRAMEBUFFER, slot, GL_TEXTURE_2D, name, 0);
    if (level(GL_TEXTURE_WIDTH) != w || level(GL_TEXTURE_HEIGHT) != h ||
        static_cast<GLenum>(level(GL_TEXTURE_INTERNAL_FORMAT)) != format ||
        attachment(slot, GL_FRAMEBUFFER_ATTACHMENT_COMPONENT_TYPE) != (normalized ? GL_UNSIGNED_NORMALIZED : GL_FLOAT) ||
        attachment(slot, GL_FRAMEBUFFER_ATTACHMENT_COLOR_ENCODING) != GL_LINEAR)
        throw std::runtime_error("Driver did not allocate the requested linear attachment format");
}

void sceneOutputs(bool temporal) {
    constexpr GLenum slots[]{GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2};
    glDrawBuffers(temporal ? 3 : 1, slots);
}

constexpr GLenum resolveSlots[]{GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};

void checkComplete(const char* label, int w, int h) {
    const auto status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        std::ostringstream message;
        message << "Incomplete " << label << " framebuffer " << w << 'x' << h << " status=0x" << std::hex << status;
        throw std::runtime_error(message.str());
    }
}

void fullscreenState(int w, int h) {
    glViewport(0, 0, w, h);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_FRAMEBUFFER_SRGB);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
}
} // namespace

struct HdrTarget::Storage {
    GLuint fbo{}, color{}, depth{}, motion{}, reason{};
    GLuint linearDepth[2]{}, historyColor[2]{}, resolveFbo[2]{};
    unsigned writeIndex = 0;
    int width{}, height{}, depthBits{};
    GLenum format{};
    std::uint64_t bytes{};
    ~Storage() {
        if (fbo) glDeleteFramebuffers(1, &fbo);
        glDeleteFramebuffers(2, resolveFbo);
        if (depth) glDeleteRenderbuffers(1, &depth);
        const GLuint textures[]{color, motion, reason};
        glDeleteTextures(3, textures);
        glDeleteTextures(2, linearDepth);
        glDeleteTextures(2, historyColor);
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
GLuint HdrTarget::motion() const { return storage_ ? storage_->motion : 0; }
GLuint HdrTarget::linearDepth() const { return storage_ ? storage_->linearDepth[storage_->writeIndex] : 0; }
bool HdrTarget::hasHistory() const { return storage_ && storage_->resolveFbo[0] != 0; }
GLuint HdrTarget::previousDepth() const { return hasHistory() ? storage_->linearDepth[1 - storage_->writeIndex] : 0; }
GLuint HdrTarget::historyColor() const { return hasHistory() ? storage_->historyColor[1 - storage_->writeIndex] : 0; }
GLuint HdrTarget::resolvedColor() const { return hasHistory() ? storage_->historyColor[storage_->writeIndex] : 0; }
GLuint HdrTarget::reasonTexture() const { return storage_ ? storage_->reason : 0; }
std::uint64_t HdrTarget::attachmentBytes() const { return storage_ ? storage_->bytes : 0; }

void HdrTarget::resize(int w, int h, GLenum fmt, bool temporal, bool history) {
    if (w < 0 || h < 0 || (fmt != GL_RGBA8 && fmt != GL_RGBA16F && fmt != GL_RGBA32F))
        throw std::invalid_argument("Invalid HDR target dimensions or format");
    if (!w || !h) {
        storage_.reset();
        return;
    }
    if (fmt == GL_RGBA8 && temporal) throw std::invalid_argument("Display data target does not carry temporal history");
    if (history && !temporal) throw std::invalid_argument("Temporal history requires motion attachments");
    if (w == width() && h == height() && fmt == format() && temporal == (motion() != 0) && history == hasHistory()) return;
    const int limit = std::min(integer(GL_MAX_TEXTURE_SIZE), integer(GL_MAX_RENDERBUFFER_SIZE));
    constexpr std::uint64_t budget = 256ull * 1024 * 1024;
    const auto hdrBytes = fmt == GL_RGBA8 ? 4u : fmt == GL_RGBA16F ? 8u : 16u;
    const auto bytesPerPixel = hdrBytes + 4u + (temporal ? 20u : 0u) + (history ? 2u * hdrBytes + 5u : 0u);
    const auto pixels = std::uint64_t(w) * h;
    if (w > limit || h > limit || pixels > budget / bytesPerPixel)
        throw std::runtime_error("HDR dimensions exceed device limits or 256 MiB attachment budget");
    const auto bytes = pixels * bytesPerPixel;
    if (bytes > 2 * budget - attachmentBytes())
        throw std::runtime_error("HDR rebuild exceeds the combined 512 MiB attachment budget");
    if (temporal && (integer(GL_MAX_COLOR_ATTACHMENTS) < 3 || integer(GL_MAX_DRAW_BUFFERS) < 3))
        throw std::runtime_error("Temporal rendering requires three simultaneous color outputs");

    auto next = std::make_unique<Storage>();
    next->bytes = bytes;
    try {
        AllocationBindings previous;
        glGenFramebuffers(1, &next->fbo);
        glGenRenderbuffers(1, &next->depth);
        if (!next->fbo || !next->depth) throw std::runtime_error("HDR object allocation failed");
        glBindFramebuffer(GL_FRAMEBUFFER, next->fbo);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        attachTexture(next->color, GL_COLOR_ATTACHMENT0, fmt, w, h);
        if (temporal) {
            attachTexture(next->motion, GL_COLOR_ATTACHMENT1, GL_RGBA32F, w, h);
            attachTexture(next->linearDepth[0], GL_COLOR_ATTACHMENT2, GL_R32F, w, h);
        }
        glBindRenderbuffer(GL_RENDERBUFFER, next->depth);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, next->depth);
        sceneOutputs(temporal);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        checkComplete("HDR", w, h);
        next->width = w;
        next->height = h;
        next->format = fmt;
        const int depthWidth = renderbuffer(GL_RENDERBUFFER_WIDTH), depthHeight = renderbuffer(GL_RENDERBUFFER_HEIGHT);
        const int depthFormat = renderbuffer(GL_RENDERBUFFER_INTERNAL_FORMAT), samples = renderbuffer(GL_RENDERBUFFER_SAMPLES);
        const int type = attachment(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_COMPONENT_TYPE);
        const int encoding = attachment(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_COLOR_ENCODING);
        const int depthBits = next->depthBits = attachment(GL_DEPTH_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_DEPTH_SIZE);
        const int read = integer(GL_READ_BUFFER), draw = integer(GL_DRAW_BUFFER);
        const GLenum error = glGetError();
        if (depthWidth != w || depthHeight != h || (depthFormat != GL_DEPTH_COMPONENT24 && depthFormat != GL_DEPTH_COMPONENT32 &&
             depthFormat != GL_DEPTH_COMPONENT32F) || samples != 0 ||
            type != (fmt == GL_RGBA8 ? GL_UNSIGNED_NORMALIZED : GL_FLOAT) || encoding != GL_LINEAR || depthBits < 24 ||
            read != GL_COLOR_ATTACHMENT0 || draw != GL_COLOR_ATTACHMENT0 || error != GL_NO_ERROR) {
            std::ostringstream message;
            message << "HDR attachment mismatch: color=" << next->width << 'x' << next->height
                    << " depth=" << depthWidth << 'x' << depthHeight << " bits=" << depthBits << " samples=" << samples
                    << std::hex << " colorFmt=" << next->format << " depthFmt=" << depthFormat << " type=" << type
                    << " encoding=" << encoding << " read=" << read << " draw=" << draw << " error=" << error;
            throw std::runtime_error(message.str());
        }
        if (history) {
            // Test both raw depth images on the actual scene FBO. Each completed
            // frame changes only which image is attached at location 2.
            attachTexture(next->linearDepth[1], GL_COLOR_ATTACHMENT2, GL_R32F, w, h);
            checkComplete("alternate raw depth", w, h);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT2, GL_TEXTURE_2D, next->linearDepth[0], 0);

            glGenFramebuffers(2, next->resolveFbo);
            for (unsigned i = 0; i < 2; ++i) {
                if (!next->resolveFbo[i]) throw std::runtime_error("Resolve framebuffer allocation failed");
                glBindFramebuffer(GL_FRAMEBUFFER, next->resolveFbo[i]);
                attachTexture(next->historyColor[i], GL_COLOR_ATTACHMENT0, fmt, w, h, GL_LINEAR);
                if (i == 0) attachTexture(next->reason, GL_COLOR_ATTACHMENT1, GL_R8, w, h);
                else glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, next->reason, 0);
                glDrawBuffers(2, resolveSlots);
                glReadBuffer(GL_COLOR_ATTACHMENT0);
                checkComplete("temporal resolve", w, h);
            }
            if (const GLenum error = glGetError(); error != GL_NO_ERROR) {
                std::ostringstream message;
                message << "GL error allocating temporal history attachments: 0x" << std::hex << error;
                throw std::runtime_error(message.str());
            }
        }
    } catch (const std::exception& failure) {
        // AllocationBindings has restored the caller's framebuffer and bindings.
        // Some drivers set an error on storage creation, then report zero dimensions.
        // Collect those error flags here so the retained target can still be drawn.
        const GLenum first = glGetError();
        if (first == GL_NO_ERROR) throw;
        std::ostringstream message;
        message << failure.what() << "; allocation GL errors: 0x" << std::hex << first;
        for (GLenum error = glGetError(); error != GL_NO_ERROR; error = glGetError())
            message << ", 0x" << error;
        throw std::runtime_error(message.str());
    }
    storage_ = std::move(next);
}

void HdrTarget::begin() const {
    if (!storage_) throw std::logic_error("Empty HDR framebuffer");
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer());
    if (hasHistory())
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT2, GL_TEXTURE_2D, linearDepth(), 0);
    enableSceneOutputs();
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
    constexpr float background[]{0.018f, 0.023f, 0.032f, 1.f};
    constexpr float invalid[]{0.f, 0.f, 0.f, 0.f};
    glClearBufferfv(GL_COLOR, 0, background);
    if (motion()) {
        glClearBufferfv(GL_COLOR, 1, invalid);
        glClearBufferfv(GL_COLOR, 2, invalid);
    }
    glClear(GL_DEPTH_BUFFER_BIT);
}

void HdrTarget::enableSceneOutputs() const { sceneOutputs(motion() != 0); }

void HdrTarget::bindRead() const {
    if (!storage_) throw std::logic_error("Empty HDR framebuffer");
    glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer());
    glReadBuffer(GL_COLOR_ATTACHMENT0);
}

void HdrTarget::bindResolve() const {
    if (!hasHistory()) throw std::logic_error("Temporal resolve requires allocated history");
    glBindFramebuffer(GL_FRAMEBUFFER, storage_->resolveFbo[storage_->writeIndex]);
    glDrawBuffers(2, resolveSlots);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    fullscreenState(width(), height());
}

void HdrTarget::commitHistory() {
    if (!hasHistory()) throw std::logic_error("Cannot commit unallocated history");
    storage_->writeIndex = 1 - storage_->writeIndex;
}

Presenter::Presenter(const std::filesystem::path& dir)
    : program_(dir / "present.vert", dir / "present.frag"),
      exposure_(program_.required("uEV")), clamp_(program_.required("uClamp")),
      motionProgram_(dir / "present.vert", dir / "motion_view.frag"),
      validity_(motionProgram_.required("uValidity")) {
    program_.set(program_.required("uHDR"), 0);
    motionProgram_.set(motionProgram_.required("uMotion"), 0);
}

namespace {
void beginPresentation(GLuint texture, int w, int h) {
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDrawBuffer(GL_BACK);
    fullscreenState(w, h);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture);
}
} // namespace

void Presenter::draw(const HdrTarget& target, int w, int h, float ev, bool clampMode) const {
    drawColor(target.color(), w, h, ev, clampMode);
}

void Presenter::drawColor(GLuint texture, int w, int h, float ev, bool clampMode) const {
    if (!texture || w <= 0 || h <= 0 || !(ev >= -4 && ev <= 4))
        throw std::invalid_argument("Presentation requires allocated HDR, positive dimensions and EV in [-4,4]");
    beginPresentation(texture, w, h);
    program_.use();
    program_.set(exposure_, ev);
    program_.set(clamp_, static_cast<int>(clampMode));
    drawTriangle();
}

void Presenter::drawMotion(const HdrTarget& target, bool validity) const {
    if (!target.motion()) throw std::logic_error("Motion preview requires a temporal scene target");
    beginPresentation(target.motion(), target.width(), target.height());
    motionProgram_.use();
    motionProgram_.set(validity_, static_cast<int>(validity));
    drawTriangle();
}

void Presenter::drawTriangle() const {
    triangle_.bind();
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glUseProgram(0);
    glBindTexture(GL_TEXTURE_2D, 0);
}
} // namespace renderlab
