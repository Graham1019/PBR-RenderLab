#version 410 core
in vec2 uv;
layout(location = 0) out vec4 outColor;
uniform samplerCube uSky;
uniform mat3 uEyeToEnvironment;
uniform mat4 uInverseProjection;
uniform float uEnvIntensity;
void main() {
    // Homogeneous perspective coordinates at the near plane share the eye-ray direction.
    vec4 eyeRay = uInverseProjection * vec4(2.0 * uv - 1.0, -1.0, 1.0);
    vec3 direction = uEyeToEnvironment * eyeRay.xyz;
    outColor = vec4(textureLod(uSky, direction, 0.0).rgb * uEnvIntensity, 1.0);
}
