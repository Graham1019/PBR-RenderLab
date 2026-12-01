#include "temporal_resolver.hpp"

#include <array>
#include <cmath>
#include <stdexcept>

namespace renderlab {

TemporalResolver::TemporalResolver(const std::filesystem::path& dir)
    : program_(dir / "present.vert", dir / "temporal_resolve.frag"),
      valid_(program_.required("uHistoryValid")), weight_(program_.required("uHistoryWeight")),
      jitter_(program_.required("uJitter")) {
    constexpr std::array inputs{"uCurrent", "uMotion", "uRawDepth", "uHistory"};
    for (std::size_t i = 0; i < inputs.size(); ++i)
        program_.set(program_.required(inputs[i]), static_cast<int>(i));
}

void TemporalResolver::draw(const HdrTarget& target, const TemporalFrame& frame,
                            float historyWeight, bool clip) const {
    if (!target.hasHistory() || !(historyWeight >= 0 && historyWeight <= .98f))
        throw std::invalid_argument("Temporal resolve requires history targets and a history weight in [0,.98]");
    if (clip) throw std::invalid_argument("History clipping is unavailable in this resolve stage");

    const auto jitter = frame.jitterUV();
    if (!std::isfinite(jitter.x) || !std::isfinite(jitter.y))
        throw std::invalid_argument("Temporal resolve requires finite projection jitter");
    const std::array inputs{target.color(), target.motion(), target.linearDepth(), target.historyColor()};
    for (GLuint texture : inputs) {
        if (!texture || texture == target.resolvedColor() || texture == target.reasonTexture())
            throw std::logic_error("Missing resolve input or framebuffer feedback");
    }
    target.bindResolve();
    program_.use();
    program_.set(valid_, static_cast<int>(frame.valid()));
    program_.set(weight_, historyWeight);
    program_.set(jitter_, glm::vec4(jitter, frame.previousJitterUV()));
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(i));
        glBindTexture(GL_TEXTURE_2D, inputs[i]);
    }
    triangle_.bind();
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glUseProgram(0);
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(i));
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    glActiveTexture(GL_TEXTURE0);
}

} // namespace renderlab
