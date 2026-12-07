#version 410 core

layout(location = 0) out vec4 resolved;
layout(location = 1) out float reason;
uniform sampler2D uCurrent;
uniform sampler2D uMotion;
uniform sampler2D uRawDepth;
uniform sampler2D uHistory;
uniform sampler2D uPreviousDepth;
uniform bool uHistoryValid;
uniform bool uClipHistory;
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

bool positiveFinite(float depth) {
    return depth > 0.0 && !isnan(depth) && !isinf(depth);
}

// For a planar primitive reciprocal eye depth is affine in screen coordinates.
// A derivative contributes only where both neighbours support a monotone slope.
// An isolated depth step with a flat neighbour therefore gives zero allowance.
float inverseSlope(ivec2 p, ivec2 axis, ivec2 size, float inverseCenter) {
    ivec2 lo = p - axis, hi = p + axis;
    if (any(lessThan(lo, ivec2(0))) || any(greaterThanEqual(hi, size))) return 0.0;
    float before = texelFetch(uPreviousDepth, lo, 0).r;
    float after = texelFetch(uPreviousDepth, hi, 0).r;
    if (!positiveFinite(before) || !positiveFinite(after)) return 0.0;
    float left = inverseCenter - 1.0 / before;
    float right = 1.0 / after - inverseCenter;
    if (sign(left) != sign(right)) return 0.0;
    return min(abs(left), abs(right));
}

bool depthMatches(vec2 uv, float expected, ivec2 size) {
    vec2 pixel = uv * vec2(size);
    ivec2 nearest = ivec2(floor(pixel));
    float stored = texelFetch(uPreviousDepth, nearest, 0).r;
    if (!positiveFinite(stored) || !positiveFinite(expected)) return false;
    // R32F storage plus two MVP/eye-depth interpolations: 32 float eps relative
    // and a 10 micrometre floor in the scene's metre units.
    float numeric = 1.e-5 + 3.8146973e-6 * max(expected, stored);
    float difference = abs(expected - stored);
    if (difference <= numeric) return true;
    float inverseCenter = 1.0 / stored;
    vec2 slopes = vec2(inverseSlope(nearest, ivec2(1,0), size, inverseCenter),
                       inverseSlope(nearest, ivec2(0,1), size, inverseCenter));
    vec2 offset = abs(pixel - (vec2(nearest) + .5));
    // |dA - dB| = |1/dA - 1/dB| * dA * dB. No averaging of depth taps.
    float footprint = dot(offset, slopes) * expected * stored;
    return difference <= numeric + footprint;
}

// Clip in scene-linear RGB. A zero-width box clamps to the exact channel value.
bool constrainHistory(ivec2 center, ivec2 size, inout vec3 history) {
    vec3 lo = texelFetch(uCurrent, center, 0).rgb;
    vec3 hi = lo;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            ivec2 texel = clamp(center + ivec2(x, y), ivec2(0), size - 1);
            vec3 sampleColor = texelFetch(uCurrent, texel, 0).rgb;
            if (!finiteRGB(sampleColor)) return false;
            lo = min(lo, sampleColor);
            hi = max(hi, sampleColor);
        }
    }
    history = clamp(history, lo, hi);
    return true;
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
    vec2 sampleRawUV = (vec2(samplePixel) + .5) / vec2(size);
    vec2 previousRawUV = sampleRawUV - motion.xy + uJitter.zw - uJitter.xy;
    if (!insideUV(previousRawUV)) return;
    if (!depthMatches(previousRawUV, motion.z, size)) {
        reason = 4.0 / 255.0;
        return;
    }
    vec3 history = texture(uHistory, historyColorUV).rgb;
    if (!finiteRGB(history)) return;
    if (uClipHistory && !constrainHistory(samplePixel, size, history)) return;
    vec3 color = mix(current, history, uHistoryWeight);
    if (!finiteRGB(color)) return;
    resolved = vec4(color, 1);
    reason = 0.0;
}
