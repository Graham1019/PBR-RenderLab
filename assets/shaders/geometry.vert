#version 410 core

layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 uv;

uniform mat4 uModel;
uniform mat3 uNormalMatrix;
uniform mat4 uView;
uniform mat4 uProjection;

out vec3 worldNormal;
out float eyeDepth;

void main() {
    vec4 worldPosition = uModel * vec4(position, 1.0);
    vec4 viewPosition = uView * worldPosition;
    worldNormal = normalize(uNormalMatrix * normal);
    eyeDepth = -viewPosition.z;
    gl_Position = uProjection * viewPosition;
}
