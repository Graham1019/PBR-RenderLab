#pragma once

#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>

#include <cstddef>
#include <optional>
#include <vector>

namespace renderlab {

// Snapshots advance together only after the scene and history outputs are complete.
class TemporalFrame {
public:
    void begin(const glm::mat4& view, const glm::mat4& projection, glm::vec2 jitterUV, bool reset) {
        current_ = {view, projection * view, jitterUV};
        valid_ = committed_ && !reset;
        pendingModels_.clear();
    }

    // IDs are dense per scene. A missing ID in the last complete frame is a new surface.
    const glm::mat4* record(std::size_t id, const glm::mat4& model) {
        if (pendingModels_.size() <= id) pendingModels_.resize(id + 1);
        pendingModels_[id] = model;
        if (!valid_ || id >= previousModels_.size() || !previousModels_[id]) return nullptr;
        return &*previousModels_[id];
    }

    void commit() {
        previous_ = current_;
        previousModels_.swap(pendingModels_);
        committed_ = true;
    }

    bool valid() const { return valid_; }
    glm::vec2 jitterUV() const { return current_.jitter; }
    glm::vec2 previousJitterUV() const { return valid_ ? previous_.jitter : current_.jitter; }
    const glm::mat4& view() const { return current_.view; }
    const glm::mat4& viewProjection() const { return current_.vp; }
    const glm::mat4& previousView() const { return valid_ ? previous_.view : current_.view; }
    const glm::mat4& previousViewProjection() const { return valid_ ? previous_.vp : current_.vp; }

private:
    struct Camera {
        glm::mat4 view{1}, vp{1};
        glm::vec2 jitter{};
    };
    Camera previous_, current_;
    std::vector<std::optional<glm::mat4>> previousModels_, pendingModels_;
    bool committed_ = false, valid_ = false;
};

} // namespace renderlab
