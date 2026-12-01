#pragma once

#include <glm/vec2.hpp>

#include <filesystem>

namespace renderlab {

class HdrTarget;

// Diagnostic path only. The caller owns a fresh output directory, supplies the
// active scene's frame metadata, and calls before HdrTarget::commitHistory().
void captureTemporalFrame(const std::filesystem::path& dir, int index, const HdrTarget& target,
                          bool resolved, double sceneTime, int phase, unsigned historyAge,
                          glm::vec2 jitterUV, const char* aaMode, bool clip, const char* resetReason);

} // namespace renderlab
