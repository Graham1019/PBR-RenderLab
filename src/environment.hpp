#pragma once

#include "gpu.hpp"
#include "panorama.hpp"

namespace renderlab {

struct BakeConfig {
    int cube = 128, diffuse = 16, specular = 64, lut = 64, samples = 256;
};

// A bake runs in the current context. Only the four completed textures survive it.
class Environment {
public:
    Environment(const std::filesystem::path& shaderDir, const Panorama& pixels, BakeConfig config = {});
    ~Environment();
    Environment(const Environment&) = delete;
    Environment& operator=(const Environment&) = delete;
    Environment(Environment&&) noexcept;
    Environment& operator=(Environment&&) noexcept;
    GLuint radiance() const;
    GLuint irradiance() const;
    GLuint prefiltered() const;
    GLuint lut() const;
    int levels() const;
    BakeConfig config() const;

private:
    struct Storage;
    std::unique_ptr<Storage> storage_;
};
} // namespace renderlab
