#pragma once

#include "gpu.hpp"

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

    void resize(int width, int height, GLenum format = GL_RGBA16F);
    void begin() const;
    void bindRead() const;
    int width() const;
    int height() const;
    GLenum format() const;
    int depthBits() const;
    GLuint framebuffer() const;
    GLuint color() const;
    GLuint depth() const;

private:
    struct Storage;
    std::unique_ptr<Storage> storage_;
};

class Presenter {
public:
    explicit Presenter(const std::filesystem::path& shaderDir);
    void draw(const HdrTarget& source, int width, int height, float ev, bool clampMode = false) const;

private:
    ShaderProgram program_;
    ShaderProgram::Uniform exposure_, clamp_;
    VertexArray triangle_;
};

} // namespace renderlab
