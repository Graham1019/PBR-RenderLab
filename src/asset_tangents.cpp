#include "asset_internal.hpp"

#include <mikktspace.h>
#include <glm/geometric.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>
#include <tuple>

namespace renderlab::asset_detail {
namespace {
struct CornerData {
    MeshData& mesh;
    std::vector<glm::vec4> tangents;
};

CornerData& data(const SMikkTSpaceContext* ctx) {
    return *static_cast<CornerData*>(ctx->m_pUserData);
}
const Vertex& vertex(const SMikkTSpaceContext* ctx, int face, int corner) {
    const auto& mesh = data(ctx).mesh;
    return mesh.vertices[mesh.indices[3 * face + corner]];
}

bool degenerateUV(const MeshData& mesh, std::size_t first) {
    const auto& a = mesh.vertices[mesh.indices[first]].uv;
    const auto u = mesh.vertices[mesh.indices[first+1]].uv - a;
    const auto v = mesh.vertices[mesh.indices[first+2]].uv - a;
    const auto det = u.x * v.y - u.y * v.x;
    if (!std::isfinite(det)) throw std::runtime_error("non-finite UV gradient");
    return std::abs(det) < 1e-12f;
}
} // namespace

std::size_t isolateDegenerateUVs(MeshData& mesh) {
    std::map<std::uint32_t,std::uint32_t> fallback;
    std::size_t faces = 0;
    for (std::size_t i=0; i<mesh.indices.size(); i+=3) {
        if (!degenerateUV(mesh,i)) continue;
        ++faces;
        for (std::size_t corner=i; corner<i+3; ++corner) {
            auto& index = mesh.indices[corner];
            auto [it,fresh] = fallback.try_emplace(index, static_cast<std::uint32_t>(mesh.vertices.size()));
            if (fresh) {
                auto copy = mesh.vertices[index];
                copy.tangent.w = 0; // Internal per-face sentinel used by the material shader.
                mesh.vertices.push_back(copy);
            }
            index = it->second;
        }
    }
    return faces;
}

void validateTangentFaces(const MeshData& mesh) {
    for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
        const auto w = mesh.vertices[mesh.indices[i]].tangent.w;
        if (w != mesh.vertices[mesh.indices[i+1]].tangent.w ||
            w != mesh.vertices[mesh.indices[i+2]].tangent.w)
            throw std::runtime_error("mixed tangent handedness in triangle " + std::to_string(i / 3));
    }
}

void generateTangents(MeshData& mesh) {
    for (std::size_t i=0; i<mesh.indices.size(); i+=3) {
        if (degenerateUV(mesh,i)) throw std::runtime_error("degenerate UV triangle " + std::to_string(i / 3));
    }
    CornerData corners{mesh, std::vector<glm::vec4>(mesh.indices.size())};
    SMikkTSpaceInterface api{};
    api.m_getNumFaces = [](const SMikkTSpaceContext* c) { return int(data(c).mesh.indices.size() / 3); };
    api.m_getNumVerticesOfFace = [](const SMikkTSpaceContext*, int) { return 3; };
    api.m_getPosition = [](const SMikkTSpaceContext* c, float* out, int f, int v) {
        std::copy_n(glm::value_ptr(vertex(c,f,v).position), 3, out);
    };
    api.m_getNormal = [](const SMikkTSpaceContext* c, float* out, int f, int v) {
        std::copy_n(glm::value_ptr(vertex(c,f,v).normal), 3, out);
    };
    api.m_getTexCoord = [](const SMikkTSpaceContext* c, float* out, int f, int v) {
        std::copy_n(glm::value_ptr(vertex(c,f,v).uv), 2, out);
    };
    api.m_setTSpaceBasic = [](const SMikkTSpaceContext* c, const float* t, float sign, int f, int v) {
        data(c).tangents[3*f+v] = {t[0],t[1],t[2],sign};
    };
    SMikkTSpaceContext ctx{&api, &corners};
    if (!genTangSpaceDefault(&ctx)) throw std::runtime_error("MikkTSpace generation failed");

    // First tangent keeps its original vertex. Only incompatible corners get a split.
    std::vector<bool> assigned(mesh.vertices.size());
    using Split = std::tuple<std::uint32_t, float, float, float, float>;
    std::map<Split, std::uint32_t> splits;
    for (std::size_t i = 0; i < mesh.indices.size(); ++i) {
        auto& index = mesh.indices[i];
        const auto t = corners.tangents[i];
        const glm::vec3 direction(t);
        const float len = glm::length(direction);
        if (!std::isfinite(len) || std::abs(len - 1.f) > .002f ||
            std::abs(glm::dot(mesh.vertices[index].normal, direction)) > .002f || std::abs(t.w) != 1.f)
            throw std::runtime_error("MikkTSpace generated invalid tangent");
        if (!assigned[index]) {
            assigned[index] = true;
            mesh.vertices[index].tangent = t;
        } else if (mesh.vertices[index].tangent != t) {
            const auto [it, fresh] = splits.try_emplace({index,t.x,t.y,t.z,t.w},
                                                         static_cast<std::uint32_t>(mesh.vertices.size()));
            if (fresh) {
                auto split = mesh.vertices[index];
                split.tangent = t;
                mesh.vertices.push_back(split);
            }
            index = it->second;
        }
    }
    validateTangentFaces(mesh);
}

} // namespace renderlab::asset_detail
