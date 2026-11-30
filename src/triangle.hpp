#pragma once

#include <glad/gl.h>

#include <filesystem>

namespace renderlab {

class Triangle {
public:
    Triangle() = default;
    ~Triangle();
    Triangle(const Triangle&) = delete;
    Triangle& operator=(const Triangle&) = delete;

    void initialize(const std::filesystem::path& shaders);
    void draw() const;

private:
    GLuint program_ = 0;
    GLuint vao_ = 0;
    GLuint vbo_ = 0;
};

} // namespace renderlab
