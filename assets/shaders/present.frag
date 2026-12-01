#version 410 core
in vec2 uv;
layout(location = 0) out vec4 outColor;
uniform sampler2D uHDR;
uniform float uEV;
uniform bool uClamp;
vec3 linearToSRGB(vec3 x) {
    return mix(1.055 * pow(x, vec3(1.0 / 2.4)) - 0.055, 12.92 * x,
               lessThanEqual(x, vec3(0.0031308)));
}
void main() {
    vec3 exposed = texture(uHDR, uv).rgb * exp2(uEV);
    vec3 mapped = uClamp ? min(exposed, vec3(1.0)) : exposed / (1.0 + exposed);
    outColor = vec4(linearToSRGB(mapped), 1.0);
}
