#include "asset_internal.hpp"
#include "path_text.hpp"
#include "scene_math.hpp"

#include <cgltf.h>
#include <glm/geometric.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/matrix.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string_view>

extern "C" cgltf_result renderlab_parse(const cgltf_options*, const void*, cgltf_size, cgltf_data**);

namespace renderlab {
namespace {
namespace fs = std::filesystem;
using Bytes = std::vector<std::uint8_t>;
constexpr std::size_t MiB = 1024 * 1024;
constexpr std::size_t maxFile = 64 * MiB, maxInput = 128 * MiB, maxPixels = 192 * MiB;
constexpr std::size_t maxVertices = 1'000'000, maxIndices = 3'000'000;

void require(bool valid, std::string_view reason) {
    if (!valid) throw std::runtime_error(std::string(reason));
}
template<class F> auto at(std::string context, F action) {
    try { return action(); }
    catch (const std::exception& error) { throw std::runtime_error(context + ": " + error.what()); }
}
std::string label(const char* type, std::size_t index, const char* name = nullptr) {
    auto text = std::string(type) + "[" + std::to_string(index) + "]";
    return name ? text + " " + name : text;
}

Bytes readFile(const fs::path& path, std::size_t& remaining) {
    return at(utf8Text(path), [&] {
        require(fs::is_regular_file(path), "expected a regular local file");
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        require(bool(file), "could not open file");
        const auto length = file.tellg();
        require(length > 0 && length <= std::streamoff(std::min(maxFile, remaining)),
                "invalid file length or input budget exceeded");
        Bytes bytes(static_cast<std::size_t>(length));
        remaining -= bytes.size();
        file.seekg(0);
        require(bool(file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(length))),
                "short file read");
        return bytes;
    });
}

bool deviceName(std::string component) {
    if (const auto dot = component.find('.'); dot != std::string::npos) component.resize(dot);
    for (auto& c : component) if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
    return component == "NUL" || component == "CON" || component == "AUX" || component == "PRN" ||
           component == "CONIN$" || component == "CONOUT$" ||
           ((component.starts_with("COM") || component.starts_with("LPT")) && component.size() > 3 &&
            ((component[3] >= '0' && component[3] <= '9') || static_cast<unsigned char>(component[3]) >= 128));
}

fs::path localPath(const fs::path& root, std::string uriText) {
    // cgltf preserves JSON escapes. Check the entire decoded length (including escaped NUL).
    const auto length = cgltf_decode_string(uriText.data());
    std::string_view uri(uriText.data(),length);
    require(!uri.empty() && uri.front() != '/' && uri.back() != '/' &&
            uri.find_first_of("%:\\?#*|\"<>") == uri.npos, "unsupported URI (expected plain local relative path)");
    for (unsigned char c : uri) require(c >= 32 && c != 127, "control byte in URI");
    auto relative = fs::path(std::u8string(uri.begin(),uri.end()));
    require(!relative.has_root_path(), "absolute URI");
    for (const auto& part : relative) {
        auto component = utf8Text(part);
        if (component == ".") continue;
        require(!component.empty() && component != ".." && component.back() != '.' &&
                component.back() != ' ' && !deviceName(component), "unsafe URI path component");
    }
    const auto resolved = fs::canonical(root / relative);
    const auto inside = resolved.lexically_relative(root);
    require(!inside.empty() && !inside.has_root_path() && *inside.begin() != "..", "URI escapes asset root");
    return resolved;
}

std::uint32_t word(const Bytes& bytes, std::size_t offset) {
    return std::uint32_t(bytes[offset]) | std::uint32_t(bytes[offset+1]) << 8 |
           std::uint32_t(bytes[offset+2]) << 16 | std::uint32_t(bytes[offset+3]) << 24;
}
void checkContainer(const Bytes& bytes, bool glb) {
    std::size_t start = 0, jsonBytes = bytes.size();
    if (glb) {
        require(bytes.size() >= 20 && word(bytes,0) == 0x46546c67 && word(bytes,4) == 2 &&
                word(bytes,8) == bytes.size() && word(bytes,16) == 0x4e4f534a, "invalid GLB 2 header");
        start = 20;
        jsonBytes = word(bytes,12);
        require(jsonBytes <= bytes.size()-start && jsonBytes % 4 == 0, "invalid GLB JSON chunk length");
        const auto end = start + jsonBytes;
        if (end < bytes.size())
            require(bytes.size()-end >= 8 && word(bytes,end+4) == 0x004e4942 &&
                    word(bytes,end) == bytes.size()-end-8 && word(bytes,end) % 4 == 0, "invalid GLB BIN chunk");
    }
    require(jsonBytes && jsonBytes <= 8 * MiB, "JSON size exceeds subset");
    int depth = 0;
    bool quoted = false;
    for (std::size_t i = start; i < start+jsonBytes; ++i) {
        char c = char(bytes[i]);
        require(c != '\0', "embedded NUL in JSON");
        if (quoted && c == '\\') { ++i; continue; }
        if (c == '"') quoted = !quoted;
        if (quoted) continue;
        if (c == '{' || c == '[') require(++depth <= 128, "JSON nesting limit exceeded");
        if (c == '}' || c == ']') require(--depth >= 0, "unbalanced JSON");
    }
    require(!quoted && depth == 0, "unterminated JSON");
}

void validateRanges(const cgltf_data& d) {
    for (std::size_t i=0; i<d.buffer_views_count; ++i) at(label("bufferView", i), [&] {
        const auto& v = d.buffer_views[i];
        require(v.buffer && !v.has_meshopt_compression, "missing backing buffer or meshopt compression");
        require(v.size && v.offset <= v.buffer->size && v.size <= v.buffer->size - v.offset, "invalid byte range");
        require(!v.stride || (v.stride >= 4 && v.stride <= 252 && v.stride % 4 == 0), "invalid byteStride");
    });
    for (std::size_t i=0; i<d.accessors_count; ++i) at(label("accessor", i), [&] {
        const auto& a = d.accessors[i];
        require(!a.is_sparse && a.buffer_view, "sparse or unbacked accessor");
        auto component = cgltf_component_size(a.component_type), element = cgltf_calc_size(a.type,a.component_type);
        require(component && element && a.count && a.count <= maxIndices && a.stride >= element,
                "invalid component/type/count/stride");
        const auto& view = *a.buffer_view;
        require(a.offset <= view.size && element <= view.size - a.offset &&
                a.count-1 <= (view.size-a.offset-element)/a.stride, "accessor exceeds bufferView");
        require(a.offset % component == 0 && (view.offset+a.offset) % component == 0, "misaligned accessor");
    });
}

struct ParseBudget {
    std::size_t remaining = 64 * MiB; // Lifetime allocation volume bounds live and temporary parser storage.
    static void* allocate(void* user, std::size_t bytes) {
        auto& budget = static_cast<ParseBudget*>(user)->remaining;
        if (bytes > budget) return nullptr;
        budget -= bytes;
        return std::malloc(std::max<std::size_t>(bytes,1));
    }
};

bool inSceneRange(glm::dvec3 point) {
    return glm::all(glm::lessThanEqual(glm::abs(point), glm::dvec3(maxSceneCoordinate)));
}

struct Bounds {
    glm::dvec3 low{std::numeric_limits<double>::infinity()};
    glm::dvec3 high{-std::numeric_limits<double>::infinity()};
    void include(glm::dvec3 point) {
        low = glm::min(low, point);
        high = glm::max(high, point);
    }
};

double infinityNorm(const glm::dmat3& m) {
    const auto rowSums = glm::abs(m[0]) + glm::abs(m[1]) + glm::abs(m[2]);
    return std::max({rowSums.x, rowSums.y, rowSums.z});
}

void checkTransform(const glm::mat4& m) {
    const auto* values = glm::value_ptr(m);
    require(std::all_of(values, values+16, [](float v){return std::isfinite(v);}) &&
            m[0].w == 0 && m[1].w == 0 && m[2].w == 0 && m[3].w == 1,
            "non-finite or non-affine node transform");
    require(inSceneRange(glm::dvec3(m[3])), "node translation outside +/-10000 m");
    const glm::dmat3 linear(m);
    const auto stretch = infinityNorm(linear);
    require(stretch <= 1e4, "transform stretch outside supported range");
    require(glm::determinant(linear) > 0, "singular or mirrored transform");
    const auto inverseStretch = infinityNorm(glm::inverse(linear));
    require(inverseStretch <= 1e4 && stretch * inverseStretch <= 1e4,
            "inverse stretch or condition number outside supported range");
}
void unitInterval(float value) {
    require(value >= 0 && value <= 1, "material factor outside [0,1]");
}
SamplerData samplerData(const cgltf_sampler* s) {
    SamplerData result;
    if (!s) return result;
    if (s->min_filter) result.minFilter = s->min_filter;
    if (s->mag_filter) result.magFilter = s->mag_filter;
    result.wrapS = s->wrap_s;
    result.wrapT = s->wrap_t;
    auto wrap = [](int v){ return v == 10497 || v == 33071 || v == 33648; };
    require((result.magFilter == 9728 || result.magFilter == 9729) &&
            (result.minFilter == 9728 || result.minFilter == 9729 || (result.minFilter >= 9984 && result.minFilter <= 9987)) &&
            wrap(result.wrapS) && wrap(result.wrapT), "invalid sampler filter/wrap");
    return result;
}

class Importer {
public:
    Importer(cgltf_data& data, fs::path root, std::size_t remaining)
        : d(data), root_(std::move(root)), inputLeft(remaining) {}
    AssetData run();
private:
    cgltf_data& d;
    fs::path root_;
    std::size_t inputLeft, imageLeft = maxPixels, vertexLeft = maxVertices, indexLeft = maxIndices;
    AssetData out;
    std::vector<Bytes> storage;
    std::map<const cgltf_material*,std::size_t> materials;
    std::map<const cgltf_mesh*,std::size_t> meshes;
    std::vector<Bounds> meshBounds;
    Bounds worldBounds;
    struct ImageSource { std::size_t id; std::string mime; };
    std::map<std::string,ImageSource> images;
    std::set<const cgltf_node*> visited;
    std::size_t image(const cgltf_image& in);
    std::size_t material(const cgltf_material* in);
    PrimitiveData primitive(const cgltf_primitive& in);
    std::size_t mesh(const cgltf_mesh& in);
    void node(const cgltf_node& in, std::optional<std::size_t> parent, unsigned depth);
};

AssetData Importer::run() {
    require(d.asset.version && std::string_view(d.asset.version) == "2.0" &&
            (!d.asset.min_version || std::string_view(d.asset.min_version) == "2.0"), "expected glTF 2.0");
    if (d.extensions_required_count) throw std::runtime_error("unsupported required extension: " + std::string(d.extensions_required[0]));
    if (d.extensions_used_count) throw std::runtime_error("unsupported extension: " + std::string(d.extensions_used[0]));
    require(!d.animations_count && !d.skins_count, "animation / skin unsupported");
    require(d.scenes_count && d.nodes_count && d.nodes_count <= 4096 && d.buffers_count <= 512, "scene, node or buffer count outside subset");
    validateRanges(d);
    const auto* scene = d.scene ? d.scene : &d.scenes[0];
    // cgltf_validate checks reference structure and cycles before traversing or reading any bytes.
    require(cgltf_validate(&d) == cgltf_result_success, "cgltf structural validation failed (hierarchy, attributes, indices or byte ranges)");
    storage.resize(d.buffers_count);
    for (std::size_t i=0; i<d.buffers_count; ++i) at(label("buffer",i), [&] {
        auto& b = d.buffers[i];
        require(b.size > 0 && b.size <= maxFile, "invalid declared buffer length");
        if (b.uri) {
            storage[i] = readFile(localPath(root_, b.uri), inputLeft);
            require(storage[i].size() >= b.size, "external buffer shorter than byteLength");
            b.data = storage[i].data();
        } else {
            require(!i && d.bin && d.bin_size >= b.size && d.bin_size-b.size <= 3, "missing or invalid GLB binary buffer");
            b.data = const_cast<void*>(d.bin);
        }
    });
    for (std::size_t i=0; i<scene->nodes_count; ++i) node(*scene->nodes[i], std::nullopt, 0);
    require(!out.meshes.empty(), "selected scene contains no drawable meshes");
    out.worldLow = glm::vec3(worldBounds.low);
    out.worldHigh = glm::vec3(worldBounds.high);
    framingRadius(out.worldLow, out.worldHigh); // Check the same float bounds the interactive camera receives.
    return std::move(out);
}

std::size_t Importer::image(const cgltf_image& in) {
    require(bool(in.buffer_view) != bool(in.uri), "image needs exactly one URI or bufferView");
    fs::path path;
    std::string key;
    std::string_view mime = in.mime_type ? in.mime_type : "";
    if (in.uri) {
        path = localPath(root_, in.uri);
        key = utf8Text(path.lexically_relative(root_));
    } else {
        require(mime == "image/png" || mime == "image/jpeg", "embedded image requires PNG/JPEG mimeType");
        require(!in.buffer_view->stride, "image bufferView cannot be strided");
        key = label("bufferView",std::size_t(in.buffer_view-d.buffer_views));
    }
    // Distinguish embedded images from relative paths that happen to have the same spelling.
    auto identity = (in.uri ? "file:" : "embedded:") + key;
    auto found = images.find(identity);
    if (found != images.end()) {
        require(mime.empty() || mime == found->second.mime, "conflicting image mimeType");
        return found->second.id;
    }
    Bytes external;
    std::span<const std::uint8_t> encoded;
    if (in.uri) { external = readFile(path,inputLeft); encoded = external; }
    else encoded = {cgltf_buffer_view_data(in.buffer_view), in.buffer_view->size};
    auto decoded = asset_detail::decodeImage(encoded,key,mime,imageLeft);
    imageLeft -= decoded.rgba.size();
    const auto id = out.images.size();
    out.images.push_back(std::move(decoded));
    images.emplace(std::move(identity),ImageSource{id,encoded[0] == 137 ? "image/png" : "image/jpeg"});
    return id;
}

std::size_t Importer::material(const cgltf_material* in) {
    if (auto found = materials.find(in); found != materials.end()) return found->second;
    MaterialData m;
    if (in) at(label("material",std::size_t(in-d.materials),in->name), [&] {
        require(in->alpha_mode == cgltf_alpha_mode_opaque, "only OPAQUE alphaMode is supported");
        require(!in->double_sided, "doubleSided material unsupported");
        require(!in->extensions_count && !in->unlit && !in->has_pbr_specular_glossiness && !in->has_clearcoat &&
                !in->has_transmission && !in->has_volume && !in->has_ior && !in->has_specular && !in->has_sheen &&
                !in->has_emissive_strength && !in->has_iridescence && !in->has_diffuse_transmission &&
                !in->has_anisotropy && !in->has_dispersion, "unsupported material extension");
        const auto& p = in->pbr_metallic_roughness;
        m.name = in->name ? in->name : "Material";
        m.baseColorFactor = glm::make_vec4(p.base_color_factor);
        m.metallicFactor = p.metallic_factor;
        m.roughnessFactor = p.roughness_factor;
        m.emissiveFactor = glm::make_vec3(in->emissive_factor);
        if (in->occlusion_texture.texture) m.occlusionStrength = in->occlusion_texture.scale;
        if (in->normal_texture.texture) m.normalScale = in->normal_texture.scale;
        require(std::isfinite(m.normalScale), "invalid normalScale");
        for (float v : p.base_color_factor) unitInterval(v);
        for (float v : in->emissive_factor) unitInterval(v);
        for (float v : {m.metallicFactor,m.roughnessFactor,m.occlusionStrength}) unitInterval(v);
        const cgltf_texture_view* slots[] = {&p.base_color_texture,&p.metallic_roughness_texture,&in->normal_texture,
                                            &in->occlusion_texture,&in->emissive_texture};
        for (std::size_t i=0; i<m.textures.size(); ++i) {
            const auto& slot = *slots[i];
            if (!slot.texture) continue;
            require(slot.texcoord == 0 && !slot.has_transform, "only untransformed TEXCOORD_0 supported");
            const auto& t = *slot.texture;
            require(t.image && !t.has_basisu && !t.has_webp, "texture has no supported core image");
            m.textures[i] = TextureBinding{image(*t.image), samplerData(t.sampler)};
        }
    }); else m.name = "Default";
    const auto id = out.materials.size();
    materials.emplace(in,id);
    out.materials.push_back(std::move(m));
    return id;
}

void validateAttribute(const cgltf_accessor& a, cgltf_type type, bool uv) {
    const bool floating = a.component_type == cgltf_component_type_r_32f && !a.normalized;
    const bool normalizedUV = uv && a.normalized &&
        (a.component_type == cgltf_component_type_r_8u || a.component_type == cgltf_component_type_r_16u);
    require(a.type == type && (floating || normalizedUV), "unsupported vertex attribute format");
    require(a.buffer_view->type != cgltf_buffer_view_type_indices &&
            a.offset % 4 == 0 && (a.buffer_view->offset+a.offset) % 4 == 0 && a.stride % 4 == 0,
            "vertex attribute alignment or bufferView target invalid");
}

template<glm::length_t N>
glm::vec<N,float> attribute(const cgltf_accessor& a, std::size_t i) {
    glm::vec<N,float> value{};
    require(cgltf_accessor_read_float(&a,i,glm::value_ptr(value),N), "could not read vertex attribute");
    for (int j=0; j<N; ++j) require(std::isfinite(value[j]), "non-finite vertex attribute");
    return value;
}

PrimitiveData Importer::primitive(const cgltf_primitive& p) {
    require(p.type == cgltf_primitive_type_triangles, "only TRIANGLES primitives supported");
    require(!p.targets_count && !p.has_draco_mesh_compression && !p.mappings_count && !p.extensions_count,
            "morph targets or primitive extensions unsupported");
    const cgltf_accessor *pos=nullptr, *norm=nullptr, *uv=nullptr, *tan=nullptr;
    for (std::size_t i=0; i<p.attributes_count; ++i) {
        const auto& a = p.attributes[i];
        const cgltf_accessor** slot = nullptr;
        if (std::strcmp(a.name,"POSITION")==0) slot = &pos;
        else if (std::strcmp(a.name,"NORMAL")==0) slot = &norm;
        else if (std::strcmp(a.name,"TEXCOORD_0")==0) slot = &uv;
        else if (std::strcmp(a.name,"TANGENT")==0) slot = &tan;
        else throw std::runtime_error(std::string("unsupported attribute ") + a.name);
        require(!*slot, "duplicate vertex attribute");
        *slot = a.data;
    }
    require(pos && norm, "primitive requires POSITION and NORMAL");
    validateAttribute(*pos,cgltf_type_vec3,false);
    validateAttribute(*norm,cgltf_type_vec3,false);
    if (uv) validateAttribute(*uv,cgltf_type_vec2,true);
    if (tan) validateAttribute(*tan,cgltf_type_vec4,false);
    const auto n = pos->count;
    require(n <= vertexLeft && norm->count == n && (!uv || uv->count == n) && (!tan || tan->count == n),
            "vertex count mismatch or scene vertex limit exceeded");
    const auto count = p.indices ? p.indices->count : n;
    require(count >= 3 && count % 3 == 0 && count <= indexLeft, "invalid TRIANGLES index count or scene index limit exceeded");
    indexLeft -= count;
    PrimitiveData result;
    result.material = material(p.material);
    const auto& m = out.materials[result.material];
    require(uv || std::none_of(m.textures.begin(),m.textures.end(),[](const auto& t){return t.has_value();}),
            "textured material requires TEXCOORD_0");
    auto& geometry = result.geometry;
    geometry.vertices.reserve(n);
    for (std::size_t i=0; i<n; ++i) {
        Vertex v{};
        v.position = attribute<3>(*pos,i);
        require(inSceneRange(v.position), "POSITION outside +/-10000 m");
        v.normal = attribute<3>(*norm,i);
        require(std::abs(glm::length(v.normal)-1.f) <= .002f, "invalid non-unit NORMAL");
        if (uv) v.uv = attribute<2>(*uv,i);
        if (tan) {
            v.tangent = attribute<4>(*tan,i);
            glm::vec3 direction(v.tangent);
            require(std::abs(glm::length(direction)-1.f) <= .002f &&
                    glm::length(glm::cross(v.normal,direction)) > .001f && std::abs(v.tangent.w)==1.f,
                    "invalid TANGENT direction or handedness");
        }
        geometry.vertices.push_back(v);
    }
    if (p.indices) {
        const auto& a = *p.indices;
        require(!a.normalized && !a.buffer_view->stride &&
                a.buffer_view->type != cgltf_buffer_view_type_vertices, "invalid index accessor or bufferView");
    }
    const auto restart = !p.indices ? std::size_t(-1) :
        (p.indices->component_type == cgltf_component_type_r_8u ? 0xffu :
         p.indices->component_type == cgltf_component_type_r_16u ? 0xffffu : 0xffffffffu);
    geometry.indices.reserve(count);
    for (std::size_t i=0; i<count; ++i) {
        auto idx = p.indices ? cgltf_accessor_read_index(p.indices,i) : i;
        require(idx < n && idx != restart, "index outside vertex range or reserved restart index");
        geometry.indices.push_back(static_cast<std::uint32_t>(idx));
    }
    if (tan) {
        if (m.texture(TextureSlot::Normal))
            result.geometricNormalFaces = asset_detail::isolateDegenerateUVs(geometry);
        asset_detail::validateTangentFaces(geometry);
    }
    else if (m.texture(TextureSlot::Normal)) {
        require(count <= 1'000'000, "MikkTSpace corner budget exceeded");
        asset_detail::generateTangents(geometry);
    }
    require(geometry.vertices.size() <= vertexLeft, "split vertices exceed scene vertex limit");
    vertexLeft -= geometry.vertices.size();
    return result;
}

std::size_t Importer::mesh(const cgltf_mesh& in) {
    if (auto it = meshes.find(&in); it != meshes.end()) return it->second;
    return at(label("mesh",std::size_t(&in-d.meshes),in.name), [&] {
        require(in.primitives_count && !in.weights_count && !in.extensions_count, "empty mesh, morph weights or mesh extensions");
        ImportedMesh m;
        m.name = in.name ? in.name : "Mesh";
        for (std::size_t i=0; i<in.primitives_count; ++i)
            m.primitives.push_back(at(label("primitive",i), [&]{ return primitive(in.primitives[i]); }));
        auto id = out.meshes.size();
        meshes.emplace(&in,id);
        Bounds bounds;
        for (const auto& primitive : m.primitives)
            for (const auto& vertex : primitive.geometry.vertices) bounds.include(vertex.position);
        meshBounds.push_back(bounds);
        out.meshes.push_back(std::move(m));
        return id;
    });
}

void Importer::node(const cgltf_node& in, std::optional<std::size_t> parent, unsigned depth) {
    const auto id = out.nodes.size();
    at(label("node",std::size_t(&in-d.nodes),in.name), [&] {
        require(depth <= 128 && visited.insert(&in).second, "node hierarchy depth or duplicate node");
        require(!in.skin && !in.camera && !in.light && !in.weights_count && !in.has_mesh_gpu_instancing &&
                !in.extensions_count, "skin, camera, light, morph weights or node extensions unsupported");
        require(!in.has_matrix || !(in.has_translation || in.has_rotation || in.has_scale), "matrix and TRS both present");
        if (in.has_rotation)
            require(std::abs(glm::length(glm::make_vec4(in.rotation))-1.f) < 0.002f, "invalid rotation quaternion");
        AssetNode n;
        n.name = in.name ? in.name : "Node";
        n.parent = parent;
        cgltf_node_transform_local(&in,glm::value_ptr(n.local));
        checkTransform(n.local);
        if (in.has_matrix) {
            const glm::vec3 x = glm::normalize(glm::vec3(n.local[0])), y = glm::normalize(glm::vec3(n.local[1])),
                            z = glm::normalize(glm::vec3(n.local[2]));
            require(std::abs(glm::dot(x,y)) < .002f && std::abs(glm::dot(x,z)) < .002f &&
                    std::abs(glm::dot(y,z)) < .002f, "singular or non-TRS local matrix");
        }
        // Accepted local/parent matrices are bounded. Multiply in double and validate
        // the rounded result actually passed to the GPU, including its inverse.
        n.world = n.local;
        if (parent) {
            n.world = glm::mat4(glm::dmat4(out.nodes[*parent].world) * glm::dmat4(n.local));
            checkTransform(n.world);
        }
        if (in.mesh) {
            n.mesh = mesh(*in.mesh);
            const auto& [low, high] = meshBounds.at(*n.mesh);
            const glm::dmat4 world(n.world);
            for (int i = 0; i < 8; ++i) {
                const glm::dvec4 corner(i & 1 ? high.x : low.x, i & 2 ? high.y : low.y, i & 4 ? high.z : low.z, 1);
                const glm::dvec3 point(world * corner);
                require(inSceneRange(point), "transformed mesh bounds outside +/-10000 m");
                worldBounds.include(point);
            }
        }
        out.nodes.push_back(std::move(n));
    });
    for (std::size_t i=0; i<in.children_count; ++i) node(*in.children[i],id,depth+1);
}
} // namespace

AssetData importAsset(const std::filesystem::path& path) {
    return at(utf8Text(path), [&] {
        auto ext = utf8Text(path.extension());
        require(ext == ".glb" || ext == ".gltf", "expected .gltf or .glb");
        auto remaining = maxInput;
        auto bytes = readFile(path,remaining);
        checkContainer(bytes,ext == ".glb");
        ParseBudget budget;
        cgltf_options options{};
        options.type = ext == ".glb" ? cgltf_file_type_glb : cgltf_file_type_gltf;
        options.memory = {ParseBudget::allocate, [](void*,void* p){std::free(p);}, &budget};
        cgltf_data* raw = nullptr;
        const auto code = renderlab_parse(&options,bytes.data(),bytes.size(),&raw);
        std::unique_ptr<cgltf_data,decltype(&cgltf_free)> data(raw,cgltf_free);
        if (code != cgltf_result_success)
            throw std::runtime_error("cgltf parse/reference failure (code " + std::to_string(int(code)) + ")");
        return Importer(*data,fs::canonical(fs::absolute(path).parent_path()),remaining).run();
    });
}
} // namespace renderlab
