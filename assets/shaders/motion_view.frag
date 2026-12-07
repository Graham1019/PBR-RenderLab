#version 410 core
in vec2 uv;
layout(location = 0) out vec4 outColor;
uniform sampler2D uMotion;
uniform bool uValidity;

void main() {
    vec4 motion = texture(uMotion, uv);
    if (uValidity) {
        outColor = motion.w > 0.5 ? vec4(0.10, 0.85, 0.18, 1.0) : vec4(0.85, 0.10, 0.12, 1.0);
        return;
    }
    // R = right; G = up. Mid-grey means still. +/-8 framebuffer pixels
    // per completed frame spans the full 0..1 range of each channel.
    vec2 pixels = motion.xy * vec2(textureSize(uMotion, 0));
    vec2 encoded = clamp(0.5 + pixels / 16.0, 0.0, 1.0);
    outColor = motion.w > 0.5 ? vec4(encoded, 0.5, 1.0) : vec4(0.03, 0.03, 0.03, 1.0);
}
