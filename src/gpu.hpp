#pragma once

#include <glad/gl.h>
#include <glm/mat3x3.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include <cstddef>
#include <filesystem>

namespace renderlab {

struct MeshData;

// All owners live inside the scope of their current OpenGL context.
class Buffer {
public:
    Buffer();
    ~Buffer();
    Buffer(const Buffer&) = delete;
    Buffer& operator=(const Buffer&) = delete;
    Buffer(Buffer&& other) noexcept;
    Buffer& operator=(Buffer&& other) noexcept;

    // Leaves this buffer bound. Element buffers belong to the currently bound VAO.
    void upload(GLenum target, GLsizeiptr bytes, const void* data) const;

private:
    GLuint id_{};
};

class VertexArray {
public:
    VertexArray();
    ~VertexArray();
    VertexArray(const VertexArray&) = delete;
    VertexArray& operator=(const VertexArray&) = delete;
    VertexArray(VertexArray&& other) noexcept;
    VertexArray& operator=(VertexArray&& other) noexcept;
    void bind() const;

private:
    GLuint id_{};
};

// Configures a floating-point attribute on the bound VAO using the bound array buffer.
void setFloatAttribute(GLuint location, GLint components, GLsizei stride, std::size_t offset);

class ShaderProgram {
public:
    ShaderProgram(const std::filesystem::path& vertexPath, const std::filesystem::path& fragmentPath);
    ~ShaderProgram();
    ShaderProgram(const ShaderProgram&) = delete;
    ShaderProgram& operator=(const ShaderProgram&) = delete;
    ShaderProgram(ShaderProgram&& other) noexcept;
    ShaderProgram& operator=(ShaderProgram&& other) noexcept;
    void use() const;

    class Uniform {
        friend class ShaderProgram;
        Uniform(GLuint owner, GLint location) : owner_(owner), location_(location) {}
        GLuint owner_;
        GLint location_;
    };
    Uniform required(const char* name) const;
    Uniform optional(const char* name) const;
    void set(Uniform uniform, const glm::mat4& value) const;
    void set(Uniform uniform, const glm::mat3& value) const;
    void set(Uniform uniform, const glm::vec3& value) const;
    void set(Uniform uniform, int value) const;
    void set(Uniform uniform, float value) const;

private:
    ShaderProgram();
    GLint location(Uniform uniform) const;
    GLuint id_{};
};

class Mesh {
public:
    explicit Mesh(const MeshData& data);
    void draw() const;
    std::size_t vertexCount() const { return vertexCount_; }
    std::size_t triangleCount() const { return static_cast<std::size_t>(indexCount_) / 3; }

private:
    Buffer vertices_;
    Buffer indices_;
    VertexArray vao_;
    std::size_t vertexCount_{};
    GLsizei indexCount_{};
};

enum class DebugView { Unlit = 0, WorldNormal = 1, LinearDepth = 2 };

class GeometryProgram {
public:
    explicit GeometryProgram(const std::filesystem::path& shaderDir);
    void draw(const Mesh& mesh, const glm::mat4& model, const glm::mat3& normal,
              const glm::mat4& view, const glm::mat4& projection,
              const glm::vec3& color, DebugView mode) const;

private:
    ShaderProgram program_;
    ShaderProgram::Uniform model_, normal_, view_, projection_, color_, mode_;
};

} // namespace renderlab
