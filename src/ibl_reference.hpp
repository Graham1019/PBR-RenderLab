#pragma once

#include "brdf_reference.hpp"
#include <glm/vec2.hpp>

namespace renderlab::reference {

// Integrate outgoing specular BRDF * NoL in solid angle directly on the upper
// hemisphere. The bake samples GGX half vectors; this quadrature samples only L.
// A and B are the (1-Fc) and Fc coefficients of Schlick Fresnel, respectively.
inline glm::dvec2 integrateEnvironmentBrdf(double nv, double roughness, int rings = 96) {
    const Rgb view(std::sqrt(1-nv*nv), 0, nv);
    constexpr Rgb normal(0,0,1);
    glm::dvec2 sum(0);
    const int sectors = 2*rings;
    const double solidAngle = 2*std::numbers::pi / (rings*sectors);
    const Surface blackMirror{Rgb(0), 1, roughness};
    for (int j=0; j<rings; ++j) {
        const double cosine = (j+.5)/rings;
        const double sine = std::sqrt(1-cosine*cosine);
        for (int i=0; i<sectors; ++i) {
            const double azimuth = 2*std::numbers::pi*(i+.5)/sectors;
            const Rgb light(sine*std::cos(azimuth), sine*std::sin(azimuth), cosine);
            const auto reflection = evaluate(blackMirror,normal,view,light);
            const double fresnelWeight = reflection.fresnel.r;
            sum += glm::dvec2(1-fresnelWeight, fresnelWeight) *
                   (solidAngle * cosine * reflection.distribution * reflection.visibility);
        }
    }
    return sum;
}

} // namespace renderlab::reference
