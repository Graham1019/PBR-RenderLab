#include "ibl_lighting.hpp"
#include "environment.hpp"

#include <glm/ext/matrix_transform.hpp>
#include <glm/matrix.hpp>
#include <imgui.h>

#include <cmath>
#include <stdexcept>

namespace renderlab {

glm::mat3 IblSettings::worldToEnvironment() const {
    if (!std::isfinite(rotationDegrees) || !(intensity >= 0.f && intensity <= 8.f))
        throw std::invalid_argument("Environment requires finite yaw and intensity in [0,8]");
    const float yaw = glm::radians(std::remainder(rotationDegrees, 360.f));
    return glm::mat3(glm::rotate(glm::mat4(1), -yaw, glm::vec3(0, 1, 0)));
}

void iblControls(IblSettings& s) {
    if (!s.environment || !ImGui::CollapsingHeader("Environment lighting")) return;
    ImGui::Checkbox("Direct lights##environment", &s.direct);
    ImGui::Checkbox("Diffuse IBL", &s.diffuse);
    ImGui::Checkbox("Specular IBL", &s.specular);
    ImGui::Checkbox("Environment background", &s.background);
    ImGui::SliderFloat("Environment intensity", &s.intensity, 0.f, 8.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("Environment yaw (deg)", &s.rotationDegrees, -180.f, 180.f, "%.1f",
                       ImGuiSliderFlags_AlwaysClamp);
}

EnvironmentBackground::EnvironmentBackground(const std::filesystem::path& shaders)
    : program_(shaders / "present.vert", shaders / "environment_background.frag"),
      inverseProjection_(program_.required("uInverseProjection")),
      eyeToEnvironment_(program_.required("uEyeToEnvironment")),
      intensity_(program_.required("uEnvIntensity")) {
    program_.set(program_.required("uSky"), 8);
}

void EnvironmentBackground::draw(const IblSettings& s, const glm::mat4& view, const glm::mat4& projection) const {
    if (!s.environment || !s.background) return;
    const glm::mat3 rotation = s.worldToEnvironment() * glm::transpose(glm::mat3(view));
    program_.set(inverseProjection_, glm::inverse(projection));
    program_.set(eyeToEnvironment_, rotation);
    program_.set(intensity_, s.intensity);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
    glActiveTexture(GL_TEXTURE8);
    glBindTexture(GL_TEXTURE_CUBE_MAP, s.environment->radiance());
    program_.use();
    triangle_.bind();
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glUseProgram(0);
    glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
    glActiveTexture(GL_TEXTURE0);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
}

} // namespace renderlab
