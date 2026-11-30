#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <string>

namespace renderlab {

struct BenchmarkInfo {
    std::string sourceSha, buildConfig, device, vendor, glVersion, preset;
    int width{}, height{}, warmup{}, samples{};
    bool vsyncRequested{};
    std::string parameters;
};

// Owns a bounded query pool in the current GL context. Call begin/end around
// render submission, excluding event dispatch, readback, ImGui and swap.
class Benchmark {
public:
    explicit Benchmark(BenchmarkInfo info);
    ~Benchmark();
    Benchmark(const Benchmark&) = delete;
    Benchmark& operator=(const Benchmark&) = delete;
    Benchmark(Benchmark&&) noexcept;
    Benchmark& operator=(Benchmark&&) noexcept;

    void begin(int frameIndex, std::optional<double> wallIntervalMs);
    void end();
    // begin polls automatically. During the bounded drain, call poll once per frame.
    void poll();
    bool hasPending() const;
    void write(const std::filesystem::path& path) const;

private:
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace renderlab
