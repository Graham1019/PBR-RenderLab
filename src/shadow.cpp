#include "shadow.hpp"

#include <imgui.h>

#include <array>
#include <bit>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>

namespace renderlab {
namespace {

GLint integer(GLenum key) {
    GLint value{};
    glGetIntegerv(key, &value);
    return value;
}

struct DepthAllocationBindings {
    GLint draw = integer(GL_DRAW_FRAMEBUFFER_BINDING), read = integer(GL_READ_FRAMEBUFFER_BINDING);
    GLint texture = integer(GL_TEXTURE_BINDING_2D), unpack = integer(GL_PIXEL_UNPACK_BUFFER_BINDING);
    ~DepthAllocationBindings() {
        glBindTexture(GL_TEXTURE_2D, texture);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpack);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, read);
    }
};

GLint textureLevel(GLenum key) {
    GLint value{};
    glGetTexLevelParameteriv(GL_TEXTURE_2D,0,key,&value);
    return value;
}

} // namespace

void shadowControls(ShadowSettings& s) {
    if (!ImGui::CollapsingHeader("Directional shadows")) return;
    ImGui::Checkbox("Enable directional shadow", &s.enabled);
    ImGui::Checkbox("3 x 3 PCF", &s.pcf);
    ImGui::Checkbox("Preview shadow depth", &s.preview);
    ImGui::SliderFloat("Depth bias", &s.bias, 0.f, .02f, "%.5f", ImGuiSliderFlags_AlwaysClamp);
    const auto label = std::to_string(s.resolution);
    if (ImGui::BeginCombo("Shadow resolution", label.c_str())) {
        for (const int n : {256,512,1024,2048})
            if (ImGui::Selectable(std::to_string(n).c_str(),s.resolution==n)) s.resolution=n;
        ImGui::EndCombo();
    }
}

struct ShadowMap::Storage {
    GLuint fbo{}, depth{};
    int size{};
    ~Storage() {
        if (fbo) glDeleteFramebuffers(1,&fbo);
        if (depth) glDeleteTextures(1,&depth);
    }
};

ShadowMap::ShadowMap(const std::filesystem::path& dir)
    : depthProgram_(dir/"shadow_depth.vert",dir/"shadow_depth.frag"),
      previewProgram_(dir/"present.vert",dir/"shadow_preview.frag"),
      vp_(depthProgram_.required("uLightVP")), model_(depthProgram_.required("uShadowModel")) {
    previewProgram_.set(previewProgram_.required("uShadowPreview"),9);
}
ShadowMap::~ShadowMap() = default;
ShadowMap::ShadowMap(ShadowMap&&) noexcept = default;
ShadowMap& ShadowMap::operator=(ShadowMap&& other) noexcept {
    if (this != &other) {
        storage_ = std::move(other.storage_);
        depthProgram_ = std::move(other.depthProgram_);
        previewProgram_ = std::move(other.previewProgram_);
        vp_ = std::move(other.vp_);
        model_ = std::move(other.model_);
        triangle_ = std::move(other.triangle_);
        lightVP_ = other.lightVP_;
    }
    return *this;
}
GLuint ShadowMap::depth() const { return storage_ ? storage_->depth : 0; }
GLuint ShadowMap::framebuffer() const { return storage_ ? storage_->fbo : 0; }
int ShadowMap::resolution() const { return storage_ ? storage_->size : 0; }

void ShadowMap::resize(int size) {
    if (size < 32 || size > 4096 || !std::has_single_bit(static_cast<unsigned>(size)))
        throw std::invalid_argument("Shadow resolution must be a power of two in [32,4096]");
    if (resolution() == size) return;
    if (size > integer(GL_MAX_TEXTURE_SIZE))
        throw std::runtime_error("Shadow resolution exceeds GL_MAX_TEXTURE_SIZE");

    auto next = std::make_unique<Storage>();
    {
        DepthAllocationBindings saved;
        glGenFramebuffers(1,&next->fbo);
        glGenTextures(1,&next->depth);
        if (!next->fbo || !next->depth) throw std::runtime_error("Shadow map object allocation failed");
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0);
        glBindTexture(GL_TEXTURE_2D,next->depth);
        glTexImage2D(GL_TEXTURE_2D,0,GL_DEPTH_COMPONENT24,size,size,0,GL_DEPTH_COMPONENT,GL_UNSIGNED_INT,nullptr);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_BORDER);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_BORDER);
        constexpr std::array<float,4> border{1,1,1,1};
        glTexParameterfv(GL_TEXTURE_2D,GL_TEXTURE_BORDER_COLOR,border.data());
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_COMPARE_MODE,GL_NONE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAX_LEVEL,0);
        glBindFramebuffer(GL_FRAMEBUFFER,next->fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_TEXTURE_2D,next->depth,0);
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);
        const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        const int depthBits = textureLevel(GL_TEXTURE_DEPTH_SIZE);
        const int width = textureLevel(GL_TEXTURE_WIDTH), height = textureLevel(GL_TEXTURE_HEIGHT);
        const auto read = integer(GL_READ_BUFFER), draw = integer(GL_DRAW_BUFFER);
        const GLenum error = glGetError();
        if (status != GL_FRAMEBUFFER_COMPLETE || width != size || height != size || depthBits < 24 ||
            read != GL_NONE || draw != GL_NONE || error != GL_NO_ERROR) {
            std::ostringstream message;
            message << "Invalid shadow framebuffer: " << width << 'x' << height << " depth bits=" << depthBits
                    << " status=0x" << std::hex << status << " error=0x" << error;
            throw std::runtime_error(message.str());
        }
        next->size=size;
    }
    storage_=std::move(next);
}

void ShadowMap::begin(const glm::mat4& matrix) {
    if (!storage_) throw std::logic_error("Unallocated shadow map");
    lightVP_ = matrix;
    // Unit 9 is the only receiver binding for this depth map.
    glActiveTexture(GL_TEXTURE9);
    glBindTexture(GL_TEXTURE_2D,0);
    glActiveTexture(GL_TEXTURE0);
    glBindFramebuffer(GL_FRAMEBUFFER,framebuffer());
    glViewport(0,0,resolution(),resolution());
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_FRAMEBUFFER_SRGB);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glDisable(GL_CULL_FACE); // Thin single-sided casters also cast shadows.
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glDepthRange(0,1);
    glClearDepth(1);
    glClear(GL_DEPTH_BUFFER_BIT);
    depthProgram_.use();
    depthProgram_.set(vp_,lightVP_);
}

void ShadowMap::draw(const Mesh& mesh, const glm::mat4& model) const {
    depthProgram_.set(model_,model);
    mesh.draw();
}

void ShadowMap::preview(int width, int height) const {
    if (!storage_ || width <= 0 || height <= 0) throw std::invalid_argument("Invalid shadow depth preview");
    glBindFramebuffer(GL_FRAMEBUFFER,0);
    glDrawBuffer(GL_BACK);
    glViewport(0,0,width,height);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_FRAMEBUFFER_SRGB);
    glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
    glActiveTexture(GL_TEXTURE9);
    glBindTexture(GL_TEXTURE_2D,depth());
    previewProgram_.use();
    triangle_.bind();
    glDrawArrays(GL_TRIANGLES,0,3);
    glBindVertexArray(0);
    glUseProgram(0);
    glBindTexture(GL_TEXTURE_2D,0);
    glActiveTexture(GL_TEXTURE0);
}
} // namespace renderlab
