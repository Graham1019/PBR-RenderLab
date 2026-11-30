#version 410 core
in vec3 worldNormal;
in vec3 worldTangent;
flat in float handedness;
in vec2 uv0;
layout(location = 0) out vec4 outColor;

uniform sampler2D uBaseColor;
uniform sampler2D uMetallicRoughness;
uniform sampler2D uNormalMap;
uniform sampler2D uOcclusion;
uniform sampler2D uEmissive;
uniform int uTextures; // Bits in TextureSlot order
uniform vec4 uBaseColorFactor;
uniform vec3 uEmissiveFactor;
uniform vec4 uSurface; // metallic, roughness, normal scale, occlusion strength
uniform int uMode;
uniform bool uApplyNormal;

vec3 displaySRGB(vec3 linear) {
    return mix(1.055 * pow(linear, vec3(1.0 / 2.4)) - 0.055, 12.92 * linear,
               lessThanEqual(linear, vec3(0.0031308)));
}

vec3 mappedNormal(vec3 n, vec3 t, vec3 b) {
    // Zero marks a face whose UV derivatives cannot define a tangent frame.
    if (!uApplyNormal || (uTextures & 4) == 0 || handedness == 0.0) return n;
    vec3 local = texture(uNormalMap, uv0).rgb * 2.0 - 1.0;
    local.xy *= uSurface.z;
    if (dot(local, local) == 0.0) return n;
    return normalize(mat3(t, b, n) * local);
}

void main() {
    vec4 base = uBaseColorFactor;
    if ((uTextures & 1) != 0) base *= texture(uBaseColor, uv0);
    vec2 mr = uSurface.xy;
    if ((uTextures & 2) != 0) mr *= texture(uMetallicRoughness, uv0).bg;
    float ao = 1.0;
    if ((uTextures & 8) != 0) ao = mix(1.0, texture(uOcclusion, uv0).r, uSurface.w);
    vec3 emissive = uEmissiveFactor;
    if ((uTextures & 16) != 0) emissive *= texture(uEmissive, uv0).rgb;

    vec3 n = normalize(worldNormal);
    vec3 t = worldTangent - n * dot(n, worldTangent);
    // An untextured primitive may have no source tangent. Keep its optional basis view finite.
    if (dot(t, t) == 0.0) t = cross(abs(n.z) < 0.9 ? vec3(0,0,1) : vec3(0,1,0), n);
    t = normalize(t);
    vec3 b = handedness == 0.0 ? cross(n, t) : cross(n, t) * handedness;

    vec3 color;
    switch (uMode) {
    case 0: color = displaySRGB(base.rgb); break;
    case 1: color = vec3(mr.x); break;
    case 2: color = vec3(mr.y); break;
    case 3: color = vec3(ao); break;
    case 4: color = displaySRGB(emissive); break;
    case 5: color = 0.5 * n + 0.5; break;
    case 6: color = 0.5 * mappedNormal(n, t, b) + 0.5; break;
    case 7: color = vec3(fract(uv0), 0.0); break;
    case 8: color = base.rgb; break;
    case 9: color = 0.5 * t + 0.5; break;
    case 10: color = 0.5 * b + 0.5; break;
    case 11: color = vec3(base.a); break;
    default: color = vec3(1,0,1); break;
    }
    outColor = vec4(color, 1.0); // All M2 draw modes cover opaque primitives.
}
