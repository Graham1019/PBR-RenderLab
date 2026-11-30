#include "gpu.hpp"

#include "geometry.hpp"
#include "path_text.hpp"

#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>

namespace renderlab {
namespace {

class Shader {
public:
    explicit Shader(GLenum kind) : id_(glCreateShader(kind)) {
        if (!id_) throw std::runtime_error("glCreateShader failed");
    }
    ~Shader() { glDeleteShader(id_); }
    Shader(const Shader&) = delete;
    Shader& operator=(const Shader&) = delete;
    GLuint id() const { return id_; }

    void compile(const std::filesystem::path& path) const {
        const auto name = utf8Text(path);
        std::ifstream file(path, std::ios::binary);
        if (!file) throw std::runtime_error("Cannot open shader: " + name);
        std::ostringstream source;
        source << file.rdbuf();
        if (file.bad() || source.bad()) throw std::runtime_error("Cannot read shader: " + name);
        const std::string text = source.str();
        const char* data = text.c_str();
        glShaderSource(id_, 1, &data, nullptr);
        glCompileShader(id_);

        GLint length{};
        glGetShaderiv(id_, GL_INFO_LOG_LENGTH, &length);
        if (length > 1) {
            std::string log(static_cast<std::size_t>(length), '\0');
            glGetShaderInfoLog(id_, length, nullptr, log.data());
            std::cerr << "Shader compiler " << name << ":\n" << log.c_str() << '\n';
        }
        GLint compiled{};
        glGetShaderiv(id_, GL_COMPILE_STATUS, &compiled);
        if (compiled != GL_TRUE) throw std::runtime_error("Shader compilation failed: " + name);
    }

private:
    GLuint id_;
};

template<typename T>
GLsizeiptr bufferBytes(std::size_t count) {
    if (count > static_cast<std::size_t>(std::numeric_limits<GLsizeiptr>::max()) / sizeof(T)) {
        throw std::length_error("Mesh exceeds the maximum OpenGL buffer size");
    }
    return static_cast<GLsizeiptr>(count * sizeof(T));
}

} // namespace

Buffer::Buffer() {
    glGenBuffers(1, &id_);
    if (!id_) throw std::runtime_error("glGenBuffers failed");
}

Buffer::~Buffer() {
    if (id_) glDeleteBuffers(1, &id_);
}

Buffer::Buffer(Buffer&& other) noexcept : id_(std::exchange(other.id_, 0)) {}

Buffer& Buffer::operator=(Buffer&& other) noexcept {
    if (this != &other) {
        if (id_) glDeleteBuffers(1, &id_);
        id_ = std::exchange(other.id_, 0);
    }
    return *this;
}

void Buffer::upload(GLenum target, GLsizeiptr bytes, const void* data) const {
    if (!id_) throw std::logic_error("Cannot upload to a moved-from buffer");
    glBindBuffer(target, id_);
    glBufferData(target, bytes, data, GL_STATIC_DRAW);
    const GLenum error = glGetError();
    if (error != GL_NO_ERROR) {
        std::ostringstream message;
        message << "Buffer upload (" << bytes << " bytes) failed: GL error 0x" << std::hex << error;
        throw std::runtime_error(message.str());
    }
}

VertexArray::VertexArray() {
    glGenVertexArrays(1, &id_);
    if (!id_) throw std::runtime_error("glGenVertexArrays failed");
}

VertexArray::~VertexArray() {
    if (id_) glDeleteVertexArrays(1, &id_);
}

VertexArray::VertexArray(VertexArray&& other) noexcept : id_(std::exchange(other.id_, 0)) {}

VertexArray& VertexArray::operator=(VertexArray&& other) noexcept {
    if (this != &other) {
        if (id_) glDeleteVertexArrays(1, &id_);
        id_ = std::exchange(other.id_, 0);
    }
    return *this;
}

void VertexArray::bind() const {
    if (!id_) throw std::logic_error("Cannot bind a moved-from vertex array");
    glBindVertexArray(id_);
}

void setFloatAttribute(GLuint location, GLint components, GLsizei stride, std::size_t offset) {
    glEnableVertexAttribArray(location);
    glVertexAttribPointer(location, components, GL_FLOAT, GL_FALSE, stride,
                          reinterpret_cast<const void*>(offset));
}

ShaderProgram::ShaderProgram() : identity_(std::make_shared<const char>(0)), id_(glCreateProgram()) {
    if (!id_) throw std::runtime_error("glCreateProgram failed");
}

// Delegation establishes ownership before file I/O, compilation or linking can throw.
ShaderProgram::ShaderProgram(const std::filesystem::path& vertexPath, const std::filesystem::path& fragmentPath)
    : ShaderProgram() {
    Shader vertex(GL_VERTEX_SHADER);
    vertex.compile(vertexPath);
    Shader fragment(GL_FRAGMENT_SHADER);
    fragment.compile(fragmentPath);
    glAttachShader(id_, vertex.id());
    glAttachShader(id_, fragment.id());
    glLinkProgram(id_);

    GLint length{};
    glGetProgramiv(id_, GL_INFO_LOG_LENGTH, &length);
    if (length > 1) {
        std::string log(static_cast<std::size_t>(length), '\0');
        glGetProgramInfoLog(id_, length, nullptr, log.data());
        std::cerr << "Program linker " << utf8Text(vertexPath) << " + " << utf8Text(fragmentPath)
                  << ":\n" << log.c_str() << '\n';
    }
    GLint linked{};
    glGetProgramiv(id_, GL_LINK_STATUS, &linked);
    if (linked != GL_TRUE) {
        throw std::runtime_error("Shader link failed: " + utf8Text(vertexPath) + " + " + utf8Text(fragmentPath));
    }
    glDetachShader(id_, vertex.id());
    glDetachShader(id_, fragment.id());
}

ShaderProgram::~ShaderProgram() {
    if (id_) glDeleteProgram(id_);
}

ShaderProgram::ShaderProgram(ShaderProgram&& other) noexcept
    : identity_(std::move(other.identity_)), id_(std::exchange(other.id_, 0)) {}

ShaderProgram& ShaderProgram::operator=(ShaderProgram&& other) noexcept {
    if (this != &other) {
        if (id_) glDeleteProgram(id_);
        identity_ = std::move(other.identity_);
        id_ = std::exchange(other.id_, 0);
    }
    return *this;
}

void ShaderProgram::use() const {
    if (!id_) throw std::logic_error("Cannot use a moved-from program");
    glUseProgram(id_);
}

ShaderProgram::Uniform ShaderProgram::optional(const char* name) const {
    if (!id_) throw std::logic_error("Cannot look up a uniform in a moved-from program");
    return {identity_, glGetUniformLocation(id_, name)};
}

ShaderProgram::Uniform ShaderProgram::required(const char* name) const {
    const auto result = optional(name);
    if (result.location_ < 0) throw std::runtime_error(std::string("Missing required uniform: ") + name);
    return result;
}

GLint ShaderProgram::location(const Uniform& uniform) const {
    if (uniform.owner_.expired()) throw std::logic_error("Uniform owner has expired");
    if (!id_ || uniform.owner_.owner_before(identity_) || identity_.owner_before(uniform.owner_)) {
        throw std::logic_error("Uniform belongs to a different program");
    }
    return uniform.location_; // OpenGL ignores -1 for an inactive optional uniform.
}

void ShaderProgram::set(const Uniform& uniform, const glm::mat4& value) const {
    glProgramUniformMatrix4fv(id_, location(uniform), 1, GL_FALSE, glm::value_ptr(value));
}

void ShaderProgram::set(const Uniform& uniform, const glm::mat3& value) const {
    glProgramUniformMatrix3fv(id_, location(uniform), 1, GL_FALSE, glm::value_ptr(value));
}

void ShaderProgram::set(const Uniform& uniform, const glm::vec4& value) const {
    glProgramUniform4fv(id_, location(uniform), 1, glm::value_ptr(value));
}

void ShaderProgram::set(const Uniform& uniform, const glm::vec3& value) const {
    glProgramUniform3fv(id_, location(uniform), 1, glm::value_ptr(value));
}

void ShaderProgram::set(const Uniform& uniform, int value) const {
    glProgramUniform1i(id_, location(uniform), value);
}

void ShaderProgram::set(const Uniform& uniform, float value) const {
    glProgramUniform1f(id_, location(uniform), value);
}

Mesh::Mesh(const MeshData& data) : vertexCount_(data.vertices.size()) {
    static_assert(std::is_standard_layout_v<Vertex>);
    if (data.indices.empty() || data.indices.size() % 3 != 0) {
        throw std::invalid_argument("Expected complete indexed mesh triangles");
    }
    if (data.indices.size() > static_cast<std::size_t>(std::numeric_limits<GLsizei>::max())) {
        throw std::length_error("Mesh index count exceeds GLsizei");
    }
    if (std::any_of(data.indices.begin(), data.indices.end(),
                    [this](std::uint32_t index) { return index >= vertexCount_; })) {
        throw std::out_of_range("Mesh index exceeds vertex count");
    }

    indexCount_ = static_cast<GLsizei>(data.indices.size());
    vao_.bind();
    vertices_.upload(GL_ARRAY_BUFFER, bufferBytes<Vertex>(vertexCount_), data.vertices.data());
    indices_.upload(GL_ELEMENT_ARRAY_BUFFER, bufferBytes<std::uint32_t>(data.indices.size()), data.indices.data());
    setFloatAttribute(0, 3, sizeof(Vertex), offsetof(Vertex, position));
    setFloatAttribute(1, 3, sizeof(Vertex), offsetof(Vertex, normal));
    setFloatAttribute(2, 2, sizeof(Vertex), offsetof(Vertex, uv));
    setFloatAttribute(3, 4, sizeof(Vertex), offsetof(Vertex, tangent));
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void Mesh::draw() const {
    vao_.bind();
    glDrawElements(GL_TRIANGLES, indexCount_, GL_UNSIGNED_INT, nullptr);
    glBindVertexArray(0);
}

GeometryProgram::GeometryProgram(const std::filesystem::path& shaderDir)
    : program_(shaderDir / "geometry.vert", shaderDir / "geometry.frag"),
      model_(program_.required("uModel")), normal_(program_.required("uNormalMatrix")),
      view_(program_.required("uView")), projection_(program_.required("uProjection")),
      color_(program_.required("uColor")), mode_(program_.required("uMode")) {}

void GeometryProgram::draw(const Mesh& mesh, const glm::mat4& model, const glm::mat3& normal,
                           const glm::mat4& view, const glm::mat4& projection,
                           const glm::vec3& color, DebugView mode) const {
    program_.set(model_, model);
    program_.set(normal_, normal);
    program_.set(view_, view);
    program_.set(projection_, projection);
    program_.set(color_, color);
    program_.set(mode_, static_cast<int>(mode));
    program_.use();
    mesh.draw();
    glUseProgram(0);
}

} // namespace renderlab
