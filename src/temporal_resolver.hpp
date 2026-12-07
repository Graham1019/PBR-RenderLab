#pragma once

#include "hdr.hpp"
#include "temporal_frame.hpp"

namespace renderlab {

class TemporalResolver {
public:
    explicit TemporalResolver(const std::filesystem::path& shaderDir);
    void draw(const HdrTarget& target, const TemporalFrame& frame,
              float historyWeight, bool clip = false) const;

    void drawReasons(const HdrTarget& target) const;

private:
    ShaderProgram program_, reasons_;
    ShaderProgram::Uniform valid_, weight_, jitter_, clip_;
    VertexArray triangle_;
};

} // namespace renderlab
