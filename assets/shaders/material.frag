#version 410 core
in vec4 currentClip;
in vec4 previousClip;
in vec2 eyeDepth;
in vec3 worldPosition;
in vec3 worldNormal;
in vec3 worldTangent;
flat in float handedness;
in vec2 uv0;
layout(location = 0) out vec4 outColor;

layout(location = 1) out vec4 motionData;
layout(location = 2) out float rawDepth;
uniform bool uTemporal;
uniform bool uKnownInstance;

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
uniform vec3 uEye;
uniform vec3 uDirection; // Propagation direction, opposite of L.
uniform vec3 uDirectionalRGB;
uniform vec4 uPointPositionNear[4]; // xyz in metres, w = minimum distance squared.
uniform vec3 uPointRGB[4];

uniform samplerCube uIrradiance;
uniform samplerCube uPrefilter;
uniform sampler2D uBrdfLut;
uniform mat3 uWorldToEnvironment;
uniform vec3 uEnvironmentWeights; // diffuse multiplier, specular multiplier, last prefilter mip
uniform sampler2D uShadowDepth;
uniform mat4 uLightVP;
uniform int uShadowMode; // 0 disabled, 1 nearest depth comparison, 2 average nine comparisons
uniform float uShadowBias; // normalized light-frustum depth

const float PI = 3.141592653589793;

// Scale first so the squared length stays in [1,3]. A zero result has no direction.
vec3 unitDirection(vec3 a, float minimum) {
    vec3 v = abs(a);
    float size = max(max(v.x, v.y), v.z);
    if (!(size > minimum)) return vec3(0);
    return normalize(a / size);
}

vec3 displaySRGB(vec3 linear) {
    return mix(1.055 * pow(linear, vec3(1.0 / 2.4)) - 0.055, 12.92 * linear,
               lessThanEqual(linear, vec3(0.0031308)));
}

vec3 mappedNormal(vec3 n, vec3 t, vec3 b) {
    // Zero marks a face whose UV derivatives cannot define a tangent frame.
    if (!uApplyNormal || (uTextures & 4) == 0 || handedness == 0.0) return n;
    vec3 local = texture(uNormalMap, uv0).rgb * 2.0 - 1.0;
    if (all(equal(local.xy, vec2(0)))) return local.z < 0.0 ? -n : n;
    float scale = uSurface.z;
    // Normalize a proportional vector. Preserve axial directions even at extreme scales.
    if (local.z == 0.0) local.xy *= sign(scale);
    else if (abs(scale) > 1.0) local = vec3(local.xy * sign(scale), local.z / abs(scale));
    else local.xy *= scale;
    local = unitDirection(local, 0.0);
    if (all(equal(local, vec3(0)))) return n;
    return normalize(mat3(t, b, n) * local);
}

float compareDepth(vec3 p, ivec2 texel, ivec2 size) {
    if (any(lessThan(texel, ivec2(0))) || any(greaterThanEqual(texel, size))) return 1.0;
    float storedDepth = texelFetch(uShadowDepth, texel, 0).r;
    return p.z - uShadowBias <= storedDepth ? 1.0 : 0.0;
}

float directionalVisibility() {
    if (uShadowMode == 0) return 1.0;
    vec4 clip = uLightVP * vec4(worldPosition, 1.0);
    if (clip.w <= 0.0) return 1.0;
    vec3 p = (clip.xyz / clip.w) * 0.5 + 0.5;
    if (any(lessThan(p, vec3(0.0))) || any(greaterThan(p, vec3(1.0)))) return 1.0;
    ivec2 size = textureSize(uShadowDepth, 0);
    ivec2 center = min(ivec2(p.xy * vec2(size)), size - 1);
    if (uShadowMode == 1) return compareDepth(p, center, size);
    float visible = 0.0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
            visible += compareDepth(p, center + ivec2(x, y), size);
    return visible / 9.0;
}

void addLight(vec3 n, vec3 v, vec3 l, vec3 incident, vec3 c, float metallic, float roughness,
              vec3 f0, inout vec3 diffuse, inout vec3 specular) {
    float nl = clamp(dot(n, l), 0.0, 1.0);
    float nv = clamp(dot(n, v), 0.0, 1.0);
    if (nl <= 0.0 || nv <= 0.0) return;
    vec3 h = unitDirection(v + l, 1e-8);
    if (all(equal(h, vec3(0)))) return;
    float nh = clamp(dot(n, h), 0.0, 1.0);
    float vh = clamp(dot(v, h), 0.0, 1.0);

    float alpha = roughness * roughness;
    float a2 = alpha * alpha;
    vec3 lateral = cross(n, h);
    float width = dot(lateral, lateral) + a2 * nh * nh;
    float distribution = a2 / (PI * width * width);
    vec3 fresnel = f0 + (1.0 - f0) * pow(1.0 - vh, 5.0);

    // Compute Vis*NdotL directly, dividing numerator and denominator by max(nl,nv).
    // This keeps grazing-angle intermediates bounded without changing the sharp GGX peak.
    float scale = max(nl, nv);
    float ls = nl / scale, vs = nv / scale;
    float smith = ls * sqrt(a2 + (1.0 - a2) * nv * nv)
                + vs * sqrt(a2 + (1.0 - a2) * nl * nl);
    float projectedVisibility = 0.5 * ls / smith;
    diffuse += incident * nl * (1.0 - fresnel) * (1.0 - metallic) * c / PI;
    specular += incident * distribution * projectedVisibility * fresnel;
}

bool insideClip(vec4 clip) {
    return !any(isnan(clip)) && !any(isinf(clip)) && clip.w > 0.0 &&
           all(lessThanEqual(abs(clip.xyz), vec3(clip.w)));
}

void writeMotion() {
    motionData = vec4(0);
    rawDepth = 0.0;
    if (!uTemporal) return;
    if (isnan(eyeDepth.x) || isinf(eyeDepth.x) || eyeDepth.x <= 0.0) return;
    rawDepth = eyeDepth.x;
    if (!uKnownInstance || !insideClip(currentClip) || !insideClip(previousClip) ||
        isnan(eyeDepth.y) || isinf(eyeDepth.y) || eyeDepth.y <= 0.0) return;
    // Smooth interpolation uses the current raster clip.w. Divide both homogeneous
    // positions here, once they describe the same perspective-correct surface point.
    vec3 currentNdc = currentClip.xyz / currentClip.w;
    vec3 previousNdc = previousClip.xyz / previousClip.w;
    motionData = vec4(0.5 * (currentNdc.xy - previousNdc.xy), eyeDepth.y, 1.0);
}

void main() {
    writeMotion();
    vec4 base = uBaseColorFactor;
    if ((uTextures & 1) != 0) base *= texture(uBaseColor, uv0);
    vec2 mr = uSurface.xy;
    if ((uTextures & 2) != 0) mr *= texture(uMetallicRoughness, uv0).bg;
    float ao = 1.0;
    if ((uTextures & 8) != 0) ao = mix(1.0, texture(uOcclusion, uv0).r, uSurface.w);
    vec3 emissive = uEmissiveFactor;
    if ((uTextures & 16) != 0) emissive *= texture(uEmissive, uv0).rgb;

    vec3 n = unitDirection(worldNormal, 0.0);
    if (all(equal(n, vec3(0)))) n = vec3(0, 0, 1);
    vec3 rawTangent = unitDirection(worldTangent, 0.0);
    vec3 t = rawTangent - n * dot(n, rawTangent);
    // An untextured primitive may have no source tangent. Keep its optional basis view finite.
    if (dot(t, t) <= 1e-12) t = cross(abs(n.z) < 0.9 ? vec3(0,0,1) : vec3(0,1,0), n);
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
    case 12: case 13: case 14: case 16: case 17: {
        vec3 normal = mappedNormal(n, t, b);
        vec3 eye = unitDirection(uEye - worldPosition, 1e-8);
        vec3 diffuse = vec3(0), specular = vec3(0);
        vec3 f0 = mix(vec3(0.04), base.rgb, mr.x);
        float r = clamp(mr.y, 0.1, 1.0);
        if (any(greaterThan(uDirectionalRGB, vec3(0))))
            addLight(normal, eye, unitDirection(-uDirection, 1e-8), uDirectionalRGB * directionalVisibility(),
                     base.rgb, mr.x, r, f0, diffuse, specular);
        for (int i = 0; i < 4; ++i) {
            if (!any(greaterThan(uPointRGB[i], vec3(0)))) continue;
            vec3 delta = uPointPositionNear[i].xyz - worldPosition;
            float distance2 = max(dot(delta, delta), uPointPositionNear[i].w);
            vec3 incident = uPointRGB[i] / distance2;
            addLight(normal, eye, unitDirection(delta, 1e-8), incident,
                     base.rgb, mr.x, r, f0, diffuse, specular);
        }
        vec3 diffuseIBL = vec3(0.0), specularIBL = vec3(0.0);
        float nv = clamp(dot(normal, eye), 0.0, 1.0);
        if (nv > 0.0 && uEnvironmentWeights.x > 0.0) {
            // The diffuse cubemap stores irradiance / PI. E/PI for a constant sky equals its radiance.
            vec3 irradiance = texture(uIrradiance, uWorldToEnvironment * normal).rgb;
            diffuseIBL = (1.0 - f0) * (1.0 - mr.x) * base.rgb * irradiance * ao * uEnvironmentWeights.x;
        }
        if (nv > 0.0 && uEnvironmentWeights.y > 0.0) {
            vec3 reflection = uWorldToEnvironment * reflect(-eye, normal);
            float lod = ((r - 0.1) / 0.9) * uEnvironmentWeights.z;
            vec3 prefiltered = textureLod(uPrefilter, reflection, lod).rgb;
            vec2 ab = texture(uBrdfLut, vec2(nv, r)).rg;
            specularIBL = prefiltered * (f0 * ab.x + ab.y) * uEnvironmentWeights.y;
        }
        color = uMode == 13 ? diffuse : uMode == 14 ? specular :
                uMode == 16 ? diffuseIBL : uMode == 17 ? specularIBL :
                diffuse + specular + emissive + diffuseIBL + specularIBL;
        break;
    }
    case 15: color = mix(vec3(0.04), base.rgb, mr.x); break;
    default: color = vec3(1,0,1); break;
    }
    outColor = vec4(color, 1.0);
}
