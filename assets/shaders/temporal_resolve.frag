#version 410 core

layout(location = 0) out vec4 resolved;
layout(location = 1) out float reason;
uniform sampler2D uCurrent;
uniform sampler2D uMotion;
uniform sampler2D uRawDepth;
uniform sampler2D uHistory;
uniform bool uHistoryValid;
uniform float uHistoryWeight;
uniform vec4 uJitter; // xy current / zw previous, in framebuffer UV

bool finiteRGB(vec3 v) {
    return !any(isnan(v)) && !any(isinf(v));
}

bool insideUV(vec2 p) {
    return all(greaterThanEqual(p, vec2(0))) && all(lessThan(p, vec2(1)));
}

// Evaluate a normalized separable tent in raw texel-centre coordinates. At screen
// edges replicate the last real sample. This applies only to the reconstruction taps.
vec3 reconstruct(vec2 rawCenter, ivec2 size) {
    vec2 position = rawCenter * vec2(size) - 0.5;
    ivec2 base = ivec2(floor(position));
    vec2 f = fract(position);
    ivec2 maximum = size - 1;
    vec3 c00 = texelFetch(uCurrent, clamp(base, ivec2(0), maximum), 0).rgb;
    vec3 c10 = texelFetch(uCurrent, clamp(base + ivec2(1,0), ivec2(0), maximum), 0).rgb;
    vec3 c01 = texelFetch(uCurrent, clamp(base + ivec2(0,1), ivec2(0), maximum), 0).rgb;
    vec3 c11 = texelFetch(uCurrent, clamp(base + ivec2(1,1), ivec2(0), maximum), 0).rgb;
    return mix(mix(c00, c10, f.x), mix(c01, c11, f.x), f.y);
}

void main() {
    ivec2 size = textureSize(uCurrent, 0);
    vec2 canonicalUV = gl_FragCoord.xy / vec2(size);
    vec2 rawCenter = canonicalUV + uJitter.xy;
    vec3 current = reconstruct(rawCenter, size);
    reason = 3.0 / 255.0;
    if (!finiteRGB(current)) {
        resolved = vec4(1, 0, 1, 1);
        return;
    }
    resolved = vec4(current, 1);
    if (!uHistoryValid) {
        reason = 1.0 / 255.0;
        return;
    }
    if (!insideUV(rawCenter)) return;
    // Nearest surface to the filter centre supplies every geometry datum.
    ivec2 samplePixel = ivec2(floor(rawCenter * vec2(size)));
    float depth = texelFetch(uRawDepth, samplePixel, 0).r;
    if (depth == 0.0) {
        reason = 2.0 / 255.0;
        return;
    }
    vec4 motion = texelFetch(uMotion, samplePixel, 0);
    if (depth < 0.0 || isnan(depth) || isinf(depth) || motion.w != 1.0 ||
        any(isnan(motion)) || any(isinf(motion))) return;
    vec2 historyColorUV = canonicalUV - motion.xy;
    if (!insideUV(historyColorUV)) return;
    vec3 history = texture(uHistory, historyColorUV).rgb;
    if (!finiteRGB(history)) return;
    vec3 color = mix(current, history, uHistoryWeight);
    if (!finiteRGB(color)) return;
    resolved = vec4(color, 1);
    reason = 0.0;
}
