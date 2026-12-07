#version 410 core

layout(location = 0) out vec4 outColor;
uniform sampler2D uReason;

void main() {
    int code = int(round(texelFetch(uReason, ivec2(gl_FragCoord.xy), 0).r * 255.0));
    vec3 color;
    if (code == 0) color = vec3(.12, .78, .43);        // accepted: green
    else if (code == 1) color = vec3(.32, .52, .95);   // first/reset: blue
    else if (code == 2) color = vec3(.10, .12, .15);   // background: charcoal
    else if (code == 3) color = vec3(.96, .72, .12);   // invalid/outside: amber
    else color = vec3(.93, .20, .20);                  // depth mismatch: red
    outColor = vec4(color, 1.0);
}
