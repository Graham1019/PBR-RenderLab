#include "temporal_resolver.hpp"

#include <array>
#include <cmath>
#include <stdexcept>

namespace renderlab {

TemporalResolver::TemporalResolver(const std::filesystem::path& dir)
    : program_(dir / "present.vert", dir / "temporal_resolve.frag"),
      reasons_(dir / "present.vert", dir / "temporal_reasons.frag"),
      valid_(program_.required("uHistoryValid")), weight_(program_.required("uHistoryWeight")),
      jitter_(program_.required("uJitter")), clip_(program_.required("uClipHistory")) {
    constexpr std::array inputs{"uCurrent", "uMotion", "uRawDepth", "uHistory", "uPreviousDepth"};
    for (std::size_t i = 0; i < inputs.size(); ++i)
        program_.set(program_.required(inputs[i]), static_cast<int>(i));
    reasons_.set(reasons_.required("uReason"), 0);
}

void TemporalResolver::draw(const HdrTarget& target, const TemporalFrame& frame,
                            float historyWeight, bool clip) const {
    if (!target.hasHistory() || !(historyWeight >= 0 && historyWeight <= .98f))
        throw std::invalid_argument("Temporal resolve requires history targets and a history weight in [0,.98]");

    const auto jitter = frame.jitterUV();
    if (!std::isfinite(jitter.x) || !std::isfinite(jitter.y))
        throw std::invalid_argument("Temporal resolve requires finite projection jitter");
    const std::array inputs{target.color(), target.motion(), target.linearDepth(), target.historyColor(),
                            target.previousDepth()};
    for (GLuint texture : inputs) {
        if (!texture || texture == target.resolvedColor() || texture == target.reasonTexture())
            throw std::logic_error("Missing resolve input or framebuffer feedback");
    }
    target.bindResolve();
    program_.use();
    program_.set(valid_, static_cast<int>(frame.valid()));
    program_.set(weight_, historyWeight);
    program_.set(clip_, static_cast<int>(clip));
    program_.set(jitter_, glm::vec4(jitter, frame.previousJitterUV()));
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(i));
        glBindTexture(GL_TEXTURE_2D, inputs[i]);
    }
    triangle_.bind();
    // Keep the R8 integer reason codes exact, including on drivers that dither fixed-point outputs.
    const bool dither = glIsEnabled(GL_DITHER) == GL_TRUE;
    if (dither) glDisable(GL_DITHER);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    if (dither) glEnable(GL_DITHER);
    glBindVertexArray(0);
    glUseProgram(0);
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(i));
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    glActiveTexture(GL_TEXTURE0);
}

void TemporalResolver::drawReasons(const HdrTarget& target) const {
    if (!target.reasonTexture()) throw std::logic_error("Missing temporal reason texture");
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDrawBuffer(GL_BACK);
    glViewport(0, 0, target.width(), target.height());
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_FRAMEBUFFER_SRGB);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, target.reasonTexture());
    reasons_.use();
    triangle_.bind();
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glUseProgram(0);
    glBindTexture(GL_TEXTURE_2D, 0);
}

} // namespace renderlab
