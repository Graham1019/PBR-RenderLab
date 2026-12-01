#pragma once

#include "gpu.hpp"

#include <cstdint>

namespace renderlab {

// All methods and destruction require the owning context to be current.
class HdrTarget {
public:
    HdrTarget();
    ~HdrTarget();
    HdrTarget(const HdrTarget&) = delete;
    HdrTarget& operator=(const HdrTarget&) = delete;
    HdrTarget(HdrTarget&&) noexcept;
    HdrTarget& operator=(HdrTarget&&) noexcept;

    void resize(int width, int height, GLenum format = GL_RGBA16F, bool motion = false, bool history = false);
    void begin() const;
    // Requires the scene FBO bound for drawing. Restore after a color-only sky pass.
    void enableSceneOutputs() const;
    void bindRead() const;
    int width() const;
    int height() const;
    GLenum format() const;
    int depthBits() const;
    GLuint framebuffer() const;
    GLuint color() const;
    GLuint depth() const;
    GLuint motion() const;
    GLuint linearDepth() const;
    bool hasHistory() const;
    GLuint previousDepth() const;
    GLuint historyColor() const;  // Previous completed canonical result.
    GLuint resolvedColor() const; // This frame's resolve destination, until commitHistory().
    GLuint reasonTexture() const;
    void bindResolve() const;
    void commitHistory();
    std::uint64_t attachmentBytes() const;

private:
    struct Storage;
    std::unique_ptr<Storage> storage_;
};

class Presenter {
public:
    explicit Presenter(const std::filesystem::path& shaderDir);
    void draw(const HdrTarget& source, int width, int height, float ev, bool clampMode = false) const;
    void drawColor(GLuint texture, int width, int height, float ev, bool clampMode = false) const;
    void drawMotion(const HdrTarget& source, bool validity) const;

private:
    ShaderProgram program_;
    ShaderProgram::Uniform exposure_, clamp_;
    ShaderProgram motionProgram_;
    ShaderProgram::Uniform validity_;
    VertexArray triangle_;
    void drawTriangle() const;
};

} // namespace renderlab
