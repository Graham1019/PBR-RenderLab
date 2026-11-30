#pragma once

#include "gpu.hpp"

namespace renderlab {

class Triangle {
public:
    explicit Triangle(const std::filesystem::path& shaderDir);
    void draw() const;

private:
    ShaderProgram program_;
    Buffer vertices_;
    VertexArray vao_;
};

} // namespace renderlab
