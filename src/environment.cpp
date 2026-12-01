#include "environment.hpp"

#include <array>
#include <bit>
#include <chrono>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace renderlab {
namespace {
GLint integer(GLenum name) {
    GLint value{};
    glGetIntegerv(name, &value);
    return value;
}

void checkBake(const char* step) {
    if (const GLenum error = glGetError(); error != GL_NO_ERROR) {
        std::ostringstream message;
        message << "Environment bake: " << step << " GL error 0x" << std::hex << error;
        throw std::runtime_error(message.str());
    }
}

struct UnitBindings {
    GLint flat{}, cube{}, sampler{};
    void save(GLenum unit) {
        glActiveTexture(unit);
        flat = integer(GL_TEXTURE_BINDING_2D);
        cube = integer(GL_TEXTURE_BINDING_CUBE_MAP);
        sampler = integer(GL_SAMPLER_BINDING);
        glBindSampler(unit - GL_TEXTURE0, 0);
    }
    void restore(GLenum unit) const {
        glActiveTexture(unit);
        glBindTexture(GL_TEXTURE_2D, flat);
        glBindTexture(GL_TEXTURE_CUBE_MAP, cube);
        glBindSampler(unit - GL_TEXTURE0, sampler);
    }
};

struct BakeState {
    GLint draw = integer(GL_DRAW_FRAMEBUFFER_BINDING), read = integer(GL_READ_FRAMEBUFFER_BINDING);
    GLint program = integer(GL_CURRENT_PROGRAM), vao = integer(GL_VERTEX_ARRAY_BINDING);
    GLint active = integer(GL_ACTIVE_TEXTURE), unpack = integer(GL_PIXEL_UNPACK_BUFFER_BINDING);
    std::array<UnitBindings,2> units;
    std::array<GLint,4> viewport{};
    std::array<GLboolean,4> mask{};
    // The bake renders a full-screen triangle into color-only attachments.
    static constexpr std::array<GLenum,8> caps{GL_DEPTH_TEST,GL_CULL_FACE,GL_BLEND,GL_SCISSOR_TEST,
        GL_FRAMEBUFFER_SRGB,GL_RASTERIZER_DISCARD,GL_STENCIL_TEST,GL_TEXTURE_CUBE_MAP_SEAMLESS};
    std::array<GLboolean,caps.size()> enabled{};
    static constexpr std::array<GLenum,6> unpackKeys{GL_UNPACK_ALIGNMENT,GL_UNPACK_ROW_LENGTH,
        GL_UNPACK_SKIP_ROWS,GL_UNPACK_SKIP_PIXELS,GL_UNPACK_SWAP_BYTES,GL_UNPACK_LSB_FIRST};
    std::array<GLint,unpackKeys.size()> unpackValues{};
    BakeState() {
        glGetIntegerv(GL_VIEWPORT, viewport.data());
        glGetBooleanv(GL_COLOR_WRITEMASK,mask.data());
        glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
        for (std::size_t i=0; i<caps.size(); ++i) {
            enabled[i] = glIsEnabled(caps[i]);
            if (caps[i] == GL_TEXTURE_CUBE_MAP_SEAMLESS) glEnable(caps[i]);
            else glDisable(caps[i]);
        }
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        for (std::size_t i=0; i<unpackKeys.size(); ++i) {
            unpackValues[i]=integer(unpackKeys[i]);
            glPixelStorei(unpackKeys[i], unpackKeys[i]==GL_UNPACK_ALIGNMENT ? 1 : 0);
        }
        units[1].save(GL_TEXTURE1);
        units[0].save(GL_TEXTURE0);
    }
    ~BakeState() {
        for (std::size_t i=0; i<caps.size(); ++i)
            if (enabled[i]) glEnable(caps[i]); else glDisable(caps[i]);
        glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
        glColorMask(mask[0],mask[1],mask[2],mask[3]);
        for (std::size_t i=0; i<unpackKeys.size(); ++i) glPixelStorei(unpackKeys[i],unpackValues[i]);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER,unpack);
        units[0].restore(GL_TEXTURE0);
        units[1].restore(GL_TEXTURE1);
        glActiveTexture(active);
        glUseProgram(program);
        glBindVertexArray(vao);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER,draw);
        glBindFramebuffer(GL_READ_FRAMEBUFFER,read);
    }
};

struct TemporaryResources {
    GLuint panorama{}, framebuffer{};
    ~TemporaryResources() {
        if (framebuffer) glDeleteFramebuffers(1,&framebuffer);
        if (panorama) glDeleteTextures(1,&panorama);
    }
};

void filtering(GLenum target, int levels, GLenum wrapS) {
    glTexParameteri(target,GL_TEXTURE_MIN_FILTER,levels>1 ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(target,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(target,GL_TEXTURE_WRAP_S,wrapS);
    glTexParameteri(target,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    if (target == GL_TEXTURE_CUBE_MAP) glTexParameteri(target,GL_TEXTURE_WRAP_R,GL_CLAMP_TO_EDGE);
    glTexParameteri(target,GL_TEXTURE_MAX_LEVEL,levels-1);
}

int mipCount(int size) { return static_cast<int>(std::bit_width(static_cast<unsigned>(size))); }

void allocateCube(GLuint id, int size, int levels) {
    glBindTexture(GL_TEXTURE_CUBE_MAP,id);
    filtering(GL_TEXTURE_CUBE_MAP,levels,GL_CLAMP_TO_EDGE);
    for (int level=0; level<levels; ++level) {
        for (int face=0; face<6; ++face)
            glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X+face,level,GL_RGBA16F,size,size,
                         0,GL_RGBA,GL_FLOAT,nullptr);
        size /= 2;
    }
}

void validateConfig(BakeConfig c, const Panorama& p) {
    const int cubeLimit = integer(GL_MAX_CUBE_MAP_TEXTURE_SIZE);
    const int textureLimit = integer(GL_MAX_TEXTURE_SIZE);
    for (const int size : {c.cube,c.diffuse,c.specular,c.lut})
        if (size < 2 || size > 512 || !std::has_single_bit(static_cast<unsigned>(size)))
            throw std::invalid_argument("IBL bake requires power-of-two sizes in [2,512]");
    if (c.cube > cubeLimit || c.diffuse > cubeLimit || c.specular > cubeLimit ||
        c.lut > textureLimit || p.width > textureLimit || p.height > textureLimit ||
        c.samples < 16 || c.samples > 2048)
        throw std::invalid_argument("IBL bake exceeds device limits or sample range [16,2048]");
}

void renderAttachment(GLenum target, GLuint texture, int level, int size) {
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,target,texture,level);
    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        std::ostringstream message;
        message << "Incomplete IBL framebuffer: target=0x" << std::hex << target << " status=0x" << status
                << std::dec << " mip=" << level << " size=" << size;
        throw std::runtime_error(message.str());
    }
    glViewport(0,0,size,size);
    glDrawArrays(GL_TRIANGLES,0,3);
}
} // namespace

struct Environment::Storage {
    std::array<GLuint,4> textures{};
    BakeConfig config;
    ~Storage() { glDeleteTextures(static_cast<GLsizei>(textures.size()),textures.data()); }
};
Environment::~Environment() = default;
Environment::Environment(Environment&&) noexcept = default;
Environment& Environment::operator=(Environment&& other) noexcept {
    if (this != &other) storage_ = std::move(other.storage_);
    return *this;
}
GLuint Environment::radiance() const { return storage_ ? storage_->textures[0] : 0; }
GLuint Environment::irradiance() const { return storage_ ? storage_->textures[1] : 0; }
GLuint Environment::prefiltered() const { return storage_ ? storage_->textures[2] : 0; }
GLuint Environment::lut() const { return storage_ ? storage_->textures[3] : 0; }
int Environment::levels() const { return storage_ ? mipCount(storage_->config.specular) : 0; }
BakeConfig Environment::config() const { return storage_ ? storage_->config : BakeConfig{}; }

Environment::Environment(const std::filesystem::path& dir, const Panorama& pixels, BakeConfig c) {
    const auto start = std::chrono::steady_clock::now();
    validatePanorama(pixels);
    validateConfig(c,pixels);
    BakeState saved;
    storage_ = std::make_unique<Storage>();
    storage_->config = c;
    TemporaryResources transient;
    VertexArray triangle;
    ShaderProgram bake(dir/"ibl_bake.vert",dir/"ibl_bake.frag");
    glGenTextures(4,storage_->textures.data());
    glGenTextures(1,&transient.panorama);
    glGenFramebuffers(1,&transient.framebuffer);
    if (!radiance() || !irradiance() || !prefiltered() || !lut() || !transient.panorama || !transient.framebuffer)
        throw std::runtime_error("Cannot allocate IBL framebuffer and texture names");

    allocateCube(radiance(),c.cube,mipCount(c.cube));
    allocateCube(irradiance(),c.diffuse,1);
    allocateCube(prefiltered(),c.specular,levels());
    glBindTexture(GL_TEXTURE_CUBE_MAP,0);
    glBindTexture(GL_TEXTURE_2D,lut());
    filtering(GL_TEXTURE_2D,1,GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RG16F,c.lut,c.lut,0,GL_RG,GL_FLOAT,nullptr);
    glBindTexture(GL_TEXTURE_2D,transient.panorama);
    filtering(GL_TEXTURE_2D,1,GL_REPEAT);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA16F,pixels.width,pixels.height,0,GL_RGB,GL_FLOAT,pixels.rgb.data());
    checkBake("texture allocation and HDR upload");

    glBindFramebuffer(GL_FRAMEBUFFER,transient.framebuffer);
    glDrawBuffer(GL_COLOR_ATTACHMENT0);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_CUBE_MAP,0);
    triangle.bind();
    bake.use();
    bake.set(bake.required("uPanorama"),0);
    bake.set(bake.required("uEnvironment"),1);
    bake.set(bake.required("uSourceSize"),static_cast<float>(c.cube));
    bake.set(bake.required("uSamples"),c.samples);
    const auto pass = bake.required("uPass"), face = bake.required("uFace"), rough = bake.required("uRoughness");
    auto drawFaces = [&](int operation, GLuint output, int size, int level) {
        bake.set(pass,operation);
        for (int i=0; i<6; ++i) {
            bake.set(face,i);
            renderAttachment(GL_TEXTURE_CUBE_MAP_POSITIVE_X+i,output,level,size);
        }
    };
    drawFaces(0,radiance(),c.cube,0);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_CUBE_MAP_NEGATIVE_Z,0,0);
    glBindTexture(GL_TEXTURE_CUBE_MAP,radiance());
    glGenerateMipmap(GL_TEXTURE_CUBE_MAP); // Source footprint hierarchy only.
    drawFaces(1,irradiance(),c.diffuse,0);
    for (int mip=0; mip<levels(); ++mip) {
        bake.set(rough,.1f + .9f*static_cast<float>(mip)/static_cast<float>(levels()-1));
        drawFaces(2,prefiltered(),c.specular >> mip,mip);
    }
    bake.set(pass,3);
    renderAttachment(GL_TEXTURE_2D,lut(),0,c.lut);
    checkBake("face, mip and LUT rendering");
    const double ms = std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    std::cout << "IBL bake cube=" << c.cube << " diffuse=" << c.diffuse << " specular=" << c.specular
              << " levels=" << levels() << " LUT=" << c.lut << " samples=" << c.samples
              << " CPU wall ms (includes driver submission)=" << ms << '\n';
}
} // namespace renderlab
