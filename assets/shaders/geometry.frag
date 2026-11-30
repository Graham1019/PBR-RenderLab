#version 410 core

in vec3 worldNormal;
in float eyeDepth;
uniform vec3 uColor;
uniform int uMode;

layout(location = 0) out vec4 outColor;

void main() {
    vec3 color = uColor;
    if (uMode == 1) {
        color = normalize(worldNormal) * 0.5 + 0.5;
    } else if (uMode == 2) {
        // Eye-space distances of 1 m and 15 m map to black and white.
        color = vec3(clamp((eyeDepth - 1.0) / 14.0, 0.0, 1.0));
    }
    outColor = vec4(color, 1.0);
}
