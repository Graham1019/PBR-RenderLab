#include "ownership_smoke.hpp"

#include "asset_gpu.hpp"

#include <array>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace renderlab {
namespace {

struct Checks {
    std::size_t count{};

    void require(bool ok, std::string_view description) {
        if (!ok) throw std::runtime_error("Ownership regression: " + std::string(description));
        ++count;
    }

    template<class Exception, class Function>
    void rejects(Function call, std::string_view message) {
        try { call(); }
        catch (const Exception& e) {
            require(std::string_view(e.what()).find(message) != std::string_view::npos, e.what());
            return;
        }
        throw std::runtime_error("Missing rejection: " + std::string(message));
    }
};

GLuint bound(GLenum binding) {
    GLint id{};
    glGetIntegerv(binding, &id);
    return static_cast<GLuint>(id);
}

template<class Factory, class Bind, class Unbind, class Exists>
void moves(Checks& check, const char* name, Factory make, Bind bind, Unbind unbind, GLenum binding, Exists exists) {
    using Owner = decltype(make());
    static_assert(!std::is_copy_constructible_v<Owner> && !std::is_copy_assignable_v<Owner>);
    static_assert(std::is_nothrow_move_constructible_v<Owner> && std::is_nothrow_move_assignable_v<Owner>);
    GLuint old{}, carried{};
    {
        auto destination = make();
        bind(destination);
        old = bound(binding);
        unbind();
        check.require(old && exists(old), "destination was not materialized");
        {
            auto source = make();
            bind(source);
            carried = bound(binding);
            unbind();
            check.require(carried != old && exists(carried), "source was not materialized");
            Owner middle(std::move(source));
            check.rejects<std::logic_error>([&] { bind(source); }, "moved-from");
            bind(middle);
            check.require(bound(binding) == carried, "move constructor lost handle");
            unbind();
            destination = std::move(middle);
            check.rejects<std::logic_error>([&] { bind(middle); }, "moved-from");
            check.require(!exists(old), "move assignment leaked the old handle");
            auto& self = destination;
            destination = std::move(self);
            bind(destination);
            check.require(bound(binding) == carried, "self-move lost handle");
            unbind();
        }
        check.require(exists(carried), "moved-from destructor released live handle");
    }
    check.require(!exists(carried), "destructor leaked handle");
    check.require(glGetError() == GL_NO_ERROR, "GL error after move checks");
    std::cout << "ownership " << name << " old=" << old << " transferred=" << carried << " PASS\n";
}

void uniforms(Checks& check, const std::filesystem::path& dir) {
    auto make = [&] { return ShaderProgram(dir / "geometry.vert", dir / "geometry.frag"); };
    auto a = make(), b = make();
    a.use();
    const auto idA = bound(GL_CURRENT_PROGRAM);
    const auto modeA = a.required("uMode");
    const auto modeB = b.required("uMode");
    b.use();
    const auto idB = bound(GL_CURRENT_PROGRAM);
    b.set(modeB, 2);
    a.set(modeA, 1);
    auto read = [](GLuint id) {
        GLint value{};
        glGetUniformiv(id, glGetUniformLocation(id, "uMode"), &value);
        return value;
    };
    check.require(idA != idB && bound(GL_CURRENT_PROGRAM) == idB && read(idA) == 1 && read(idB) == 2,
                  "direct uniform upload changed current binding or wrong program");
    check.rejects<std::logic_error>([&] { b.set(modeA, 8); }, "different program");
    check.require(read(idB) == 2, "wrong owner modified program");
    a.set(a.optional("uAbsent"), 0.5f);
    check.rejects<std::runtime_error>([&] { a.required("uAbsent"); }, "Missing required uniform");
    glUseProgram(0);
    auto expired = [&] {
        auto temporary = make();
        return temporary.required("uMode");
    }();
    check.rejects<std::logic_error>([&] { a.set(expired, 6); }, "expired");
    b = std::move(a);
    check.rejects<std::logic_error>([&] { b.set(modeB, 7); }, "expired");
    b.set(modeA, 3);
    check.require(read(idA) == 3, "source uniform lost identity during program move");
    check.require(glGetError() == GL_NO_ERROR, "GL error after uniform tests");
    std::cout << "ownership uniform direct write, optional, missing, foreign, expired, transferred PASS\n";
}

// Trace names allocated by the real driver for one asset. Each wrapper forwards
// the original call, and scope exit restores the normal GLAD dispatch.
template<class Function>
struct GeneratedNames {
    Function generate{};
    std::array<GLuint, 8> ids{};
    std::size_t count{};

    void record(GLsizei n, GLuint* destination) {
        generate(n, destination);
        for (GLsizei i = 0; i < n; ++i) {
            if (count < ids.size()) ids[count] = destination[i];
            ++count;
        }
    }

    template<class Exists>
    void released(Checks& check, std::size_t expected, Exists exists) const {
        check.require(count == expected && count <= ids.size(), "unexpected number of GL object creations");
        for (std::size_t i = 0; i < count; ++i) check.require(!exists(ids[i]), "partial upload leaked GL object");
    }
};

class AllocationTrace {
public:
    GeneratedNames<PFNGLGENTEXTURESPROC> textures{glGenTextures};
    GeneratedNames<PFNGLGENBUFFERSPROC> buffers{glGenBuffers};
    GeneratedNames<PFNGLGENVERTEXARRAYSPROC> arrays{glGenVertexArrays};
    PFNGLCREATEPROGRAMPROC create = glCreateProgram;
    GLuint program{};

    AllocationTrace() {
        active_ = this;
        glGenTextures = recordTextures;
        glGenBuffers = recordBuffers;
        glGenVertexArrays = recordArrays;
        glCreateProgram = recordProgram;
    }
    ~AllocationTrace() {
        glCreateProgram = create;
        glGenVertexArrays = arrays.generate;
        glGenBuffers = buffers.generate;
        glGenTextures = textures.generate;
        active_ = nullptr;
    }
    AllocationTrace(const AllocationTrace&) = delete;
    AllocationTrace& operator=(const AllocationTrace&) = delete;

private:
    static inline AllocationTrace* active_{};
    static void GLAD_API_PTR recordTextures(GLsizei n, GLuint* ids) { active_->textures.record(n, ids); }
    static void GLAD_API_PTR recordBuffers(GLsizei n, GLuint* ids) { active_->buffers.record(n, ids); }
    static void GLAD_API_PTR recordArrays(GLsizei n, GLuint* ids) { active_->arrays.record(n, ids); }
    static GLuint GLAD_API_PTR recordProgram() { return active_->program = active_->create(); }
};

void sharing(Checks& check, const std::filesystem::path& dir) {
    AssetData asset;
    asset.images.push_back({"same source", 2, 2, std::vector<std::uint8_t>(16, 128)});
    MaterialData first;
    first.textures.fill(TextureBinding{});
    asset.materials.push_back(first);
    asset.materials.push_back(first);
    // One sampler change must fork this binding even though image and color space match.
    asset.materials.back().textures[0]->sampler.wrapT = GL_CLAMP_TO_EDGE;
    AllocationTrace trace;
    {
        AssetGpu upload(dir, asset);
        check.require(upload.textureCount() == 3 && trace.textures.count == 3, "scene texture deduplication");
        for (std::size_t i = 0; i < trace.textures.count; ++i) {
            glBindTexture(GL_TEXTURE_2D, trace.textures.ids[i]);
            GLint format{}, wrap{};
            glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &format);
            glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, &wrap);
            check.require(format == (i == 1 ? GL_RGBA8 : GL_SRGB8_ALPHA8), "mixed image color spaces");
            check.require(wrap == (i == 2 ? GL_CLAMP_TO_EDGE : GL_REPEAT), "mixed sampler settings");
        }
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    trace.textures.released(check, 3, glIsTexture);
    check.require(glGetError() == GL_NO_ERROR, "GL error after texture sharing");
    std::cout << "ownership one image, two color spaces, two samplers, three GL textures PASS\n";
}

void partialUpload(Checks& check, const std::filesystem::path& dir) {
    AssetData asset;
    asset.images.push_back({"ownership pixel", 1, 1, {128, 64, 32, 255}});
    auto& material = asset.materials.emplace_back();
    material.textures[0] = TextureBinding{};
    auto& mesh = asset.meshes.emplace_back();
    mesh.primitives.push_back({makePlane(), 0});
    mesh.primitives.push_back({{}, 0}); // Fails after the first plane and texture reach the GPU.
    AllocationTrace trace;
    check.rejects<std::invalid_argument>([&] { AssetGpu upload(dir, asset); }, "complete indexed mesh");
    trace.textures.released(check, 1, glIsTexture);
    trace.buffers.released(check, 4, glIsBuffer);
    trace.arrays.released(check, 2, glIsVertexArray);
    check.require(trace.program && !glIsProgram(trace.program), "partial upload leaked shader program");
    check.require(glGetError() == GL_NO_ERROR, "GL error after partial failure");
    std::cout << "ownership partial asset upload: 1 program, 1 texture, 2 VAOs, 4 buffers released PASS\n";
}

void textureState(Checks& check) {
    ImageData image{"sampler probe", 2, 2, std::vector<std::uint8_t>(16, 128)};
    Buffer unpack;
    const std::array<std::uint8_t, 8> bytes{};
    unpack.upload(GL_PIXEL_UNPACK_BUFFER, bytes.size(), bytes.data());
    const auto pbo = bound(GL_PIXEL_UNPACK_BUFFER_BINDING);
    glActiveTexture(GL_TEXTURE3);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 8);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 9);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 3);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 2);
    const auto old = bound(GL_TEXTURE_BINDING_2D);
    Texture2D texture(image, ColorSpace::SRGB, {});
    check.require(bound(GL_TEXTURE_BINDING_2D) == old && bound(GL_ACTIVE_TEXTURE) == GL_TEXTURE3,
                  "texture upload changed unit or binding");
    check.require(bound(GL_PIXEL_UNPACK_BUFFER_BINDING) == pbo && bound(GL_UNPACK_ALIGNMENT) == 8 &&
                  bound(GL_UNPACK_ROW_LENGTH) == 9 && bound(GL_UNPACK_SKIP_ROWS) == 3 && bound(GL_UNPACK_SKIP_PIXELS) == 2,
                  "texture upload changed unpack state");
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    texture.bind(TextureSlot::BaseColor);
    GLint format{}, mipWidth{};
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &format);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 1, GL_TEXTURE_WIDTH, &mipWidth);
    check.require(format == GL_SRGB8_ALPHA8 && mipWidth == 1, "incorrect storage format or missing mipmap");
    glBindTexture(GL_TEXTURE_2D, 0);
    check.require(glGetError() == GL_NO_ERROR, "GL error testing sampler state");
}

} // namespace

std::size_t verifyOwnership(const std::filesystem::path& shaderDir) {
    Checks check;
    moves(check, "buffer", [] { return Buffer{}; },
          [](auto& buffer) { const float v = 1; buffer.upload(GL_ARRAY_BUFFER, sizeof(v), &v); },
          [] { glBindBuffer(GL_ARRAY_BUFFER, 0); }, GL_ARRAY_BUFFER_BINDING, glIsBuffer);
    moves(check, "VAO", [] { return VertexArray{}; }, [](auto& vao) { vao.bind(); },
          [] { glBindVertexArray(0); }, GL_VERTEX_ARRAY_BINDING, glIsVertexArray);
    moves(check, "program", [&] { return ShaderProgram(shaderDir / "geometry.vert", shaderDir / "geometry.frag"); },
          [](auto& program) { program.use(); }, [] { glUseProgram(0); }, GL_CURRENT_PROGRAM, glIsProgram);
    moves(check, "texture", [] { return Texture2D({"owner", 1, 1, {255, 0, 0, 255}}, ColorSpace::Linear, {}); },
          [](auto& texture) { texture.bind(TextureSlot::BaseColor); },
          [] { glBindTexture(GL_TEXTURE_2D, 0); }, GL_TEXTURE_BINDING_2D, glIsTexture);
    uniforms(check, shaderDir);
    textureState(check);
    sharing(check, shaderDir);
    partialUpload(check, shaderDir);
    std::cout << "ownership assertions=" << check.count << " PASS\n";
    return check.count;
}

} // namespace renderlab
