#version 410 core
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 uv;
layout(location = 3) in vec4 tangent;

uniform mat4 uViewProjection;
uniform mat4 uModel;
uniform mat3 uNormalMatrix;
out vec3 worldPosition;
out vec3 worldNormal;
out vec3 worldTangent;
flat out float handedness;
out vec2 uv0;

void main() {
    vec4 world = uModel * vec4(position, 1.0);
    worldPosition = world.xyz;
    gl_Position = uViewProjection * world;
    worldNormal = uNormalMatrix * normal;
    worldTangent = mat3(uModel) * tangent.xyz;
    handedness = tangent.w;
    uv0 = uv;
}
