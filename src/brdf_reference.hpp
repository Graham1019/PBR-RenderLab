// Double precision oracle used only by CPU tests and the hardware smoke probes.
#pragma once

#include <glm/geometric.hpp>
#include <glm/vec3.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>

namespace renderlab::reference {

using Rgb = glm::dvec3;

struct Surface {
    Rgb color{0.5};
    double metal = 0;
    double rough = 0.5;
    Rgb emissive{0};
    double occlusion = 1;
};

struct Reflection {
    double alpha{}, distribution{}, visibility{}, cosine{};
    Rgb f0{}, fresnel{}, diffuse{}, specular{}; // BRDFs before incident radiance and cosine.
    Rgb direct(Rgb incident = Rgb(1)) const { return (diffuse + specular) * incident * cosine; }
};

inline double cosine(Rgb a, Rgb b) {
    return std::clamp(glm::dot(a, b), 0.0, 1.0);
}

inline Rgb unit(Rgb v) {
    const double peak = std::max({std::abs(v.x), std::abs(v.y), std::abs(v.z)});
    if (!(peak > 1.e-8)) return Rgb(0);
    return v / std::hypot(v.x, v.y, v.z);
}

// Projected-slope distribution and correlated masking expressed via the Smith
// Lambda function. This retains G2 and the unprojected BRDF as separate terms.
// See pbr-book.org/4ed/Reflection_Models/Roughness_Using_Microfacet_Theory.
inline Reflection evaluate(Surface surface, Rgb n, Rgb v, Rgb l) {
    Reflection result;
    result.f0 = Rgb(0.04) + (surface.color - Rgb(0.04)) * surface.metal;
    result.alpha = std::pow(std::clamp(surface.rough, 0.1, 1.0), 2.0);
    n = unit(n);
    v = unit(v);
    l = unit(l);
    const Rgb h = unit(v + l);
    const double nv = cosine(n, v), nl = cosine(n, l), nh = cosine(n, h);
    if (nv == 0 || nl == 0 || nh == 0) return result;
    result.cosine = nl;
    // Combine projected slope density and its cos^-4 Jacobian before division.
    // This keeps even a tiny positive nh representable without evaluating tan(pi/2).
    const double sineH = std::sqrt((1.0 - nh) * (1.0 + nh));
    const double ellipse = std::hypot(nh, sineH / result.alpha);
    result.distribution = 1.0 / (std::numbers::pi * std::pow(result.alpha * ellipse * ellipse, 2.0));
    const auto lambda = [&](double cosineTheta) {
        const double tangent = std::sqrt((1.0 - cosineTheta) * (1.0 + cosineTheta)) / cosineTheta;
        return (std::hypot(1.0, result.alpha * tangent) - 1.0) / 2.0;
    };
    const double g2 = 1.0 / (1.0 + lambda(nv) + lambda(nl));
    result.visibility = g2 / (4.0 * nv * nl);
    const double edgeWeight = std::pow(1.0 - cosine(v, h), 5.0);
    result.fresnel = (1.0 - edgeWeight) * result.f0 + Rgb(edgeWeight);
    result.diffuse = surface.color * ((1.0 - surface.metal) / std::numbers::pi) * (1.0 - result.fresnel);
    result.specular = result.fresnel * (result.distribution * result.visibility);
    return result;
}

struct Incident {
    Rgb towardLight, radiance;
};

inline Rgb outgoing(Surface surface, Rgb normal, Rgb view, std::span<const Incident> lights) {
    Rgb result = surface.emissive;
    for (const auto& light : lights)
        result += evaluate(surface,normal,view,light.towardLight).direct(light.radiance);
    return result;
}

inline Rgb pointIncident(Rgb color, double intensity, double distance, double minDistance) {
    return color * (intensity / std::pow(std::max(distance, minDistance), 2.0));
}

inline double expose(double linear, double ev) { return linear * std::exp2(ev); }
inline double reinhard(double exposed) { return exposed / (1.0 + exposed); }
inline double srgb(double linear) {
    return linear <= 0.0031308 ? 12.92 * linear : 1.055 * std::pow(linear, 1.0 / 2.4) - 0.055;
}
inline double decodeByte(int byte) {
    const double v = byte / 255.0;
    return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
}

} // namespace renderlab::reference
