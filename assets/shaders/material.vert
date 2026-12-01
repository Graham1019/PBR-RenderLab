#version 410 core
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 uv;
layout(location = 3) in vec4 tangent;

uniform mat4 uViewProjection;
uniform mat4 uModel;
uniform mat3 uNormalMatrix;
uniform bool uTemporal;
uniform mat4 uView;
uniform mat4 uPreviousViewProjection;
uniform mat4 uPreviousView;
uniform mat4 uPreviousModel;
uniform vec3 uJitterNdc;

out vec4 currentClip;
out vec4 previousClip;
out vec2 eyeDepth;
out vec3 worldPosition;
out vec3 worldNormal;
out vec3 worldTangent;
flat out float handedness;
out vec2 uv0;

void main() {
    vec4 world = uModel * vec4(position, 1.0);
    worldPosition = world.xyz;
    gl_Position = uViewProjection * world;
    if (uTemporal) {
        currentClip = gl_Position;
        vec4 previousWorld = uPreviousModel * vec4(position, 1.0);
        previousClip = uPreviousViewProjection * previousWorld;
        eyeDepth = -vec2((uView * world).z, (uPreviousView * previousWorld).z);
        gl_Position.xy += uJitterNdc.xy * gl_Position.w;
    }
    worldNormal = uNormalMatrix * normal;
    worldTangent = mat3(uModel) * tangent.xyz;
    handedness = tangent.w;
    uv0 = uv;
}
