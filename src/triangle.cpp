#include "triangle.hpp"
#include "path_text.hpp"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <array>
#include <cstddef>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>

namespace renderlab {
namespace {

struct Vertex {
    glm::vec2 position;
    glm::vec3 color;
};
static_assert(std::is_standard_layout_v<Vertex>);

const std::array<Vertex, 3> vertices{{
    {{-0.60f, -0.65f}, {1.00f, 0.10f, 0.12f}},
    {{ 0.84f, -0.65f}, {0.10f, 0.95f, 0.25f}},
    {{ 0.20f,  0.72f}, {0.15f, 0.35f, 1.00f}},
}};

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

        GLint length = 0;
        glGetShaderiv(id_, GL_INFO_LOG_LENGTH, &length);
        if (length > 1) {
            std::string log(static_cast<std::size_t>(length), '\0');
            glGetShaderInfoLog(id_, length, nullptr, log.data());
            std::cerr << "Shader compiler " << name << ":\n" << log.c_str() << '\n';
        }
        GLint compiled = GL_FALSE;
        glGetShaderiv(id_, GL_COMPILE_STATUS, &compiled);
        if (compiled != GL_TRUE) throw std::runtime_error("Shader compilation failed: " + name);
    }

private:
    GLuint id_;
};

} // namespace

Triangle::~Triangle() {
    glDeleteVertexArrays(1, &vao_);
    glDeleteBuffers(1, &vbo_);
    if (program_) glDeleteProgram(program_);
}

void Triangle::initialize(const std::filesystem::path& shaders) {
    const auto vertexPath = shaders / "triangle.vert";
    const auto fragmentPath = shaders / "triangle.frag";
    Shader vertex(GL_VERTEX_SHADER);
    vertex.compile(vertexPath);
    Shader fragment(GL_FRAGMENT_SHADER);
    fragment.compile(fragmentPath);
    program_ = glCreateProgram();
    if (!program_) throw std::runtime_error("glCreateProgram failed");
    glAttachShader(program_, vertex.id());
    glAttachShader(program_, fragment.id());
    glLinkProgram(program_);
    GLint length = 0;
    glGetProgramiv(program_, GL_INFO_LOG_LENGTH, &length);
    if (length > 1) {
        std::string log(static_cast<std::size_t>(length), '\0');
        glGetProgramInfoLog(program_, length, nullptr, log.data());
        std::cerr << "Program linker " << utf8Text(vertexPath) << " + " << utf8Text(fragmentPath)
                  << ":\n" << log.c_str() << '\n';
    }
    GLint linked = GL_FALSE;
    glGetProgramiv(program_, GL_LINK_STATUS, &linked);
    if (linked != GL_TRUE) {
        throw std::runtime_error("Shader link failed: " + utf8Text(vertexPath) + " + " + utf8Text(fragmentPath));
    }
    glDetachShader(program_, vertex.id());
    glDetachShader(program_, fragment.id());

    glGenVertexArrays(1, &vao_);
    glBindVertexArray(vao_);
    glGenBuffers(1, &vbo_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                          reinterpret_cast<const void*>(offsetof(Vertex, color)));
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void Triangle::draw() const {
    glUseProgram(program_);
    glBindVertexArray(vao_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glUseProgram(0);
}

} // namespace renderlab
