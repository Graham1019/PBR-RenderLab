#version 410 core
layout(location=0) in vec3 position;
uniform mat4 uLightVP, uShadowModel;
void main() {
    gl_Position = uLightVP * uShadowModel * vec4(position,1.0);
}
