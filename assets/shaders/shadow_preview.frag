#version 410 core
in vec2 uv;
layout(location=0) out vec4 outColor;
uniform sampler2D uShadowPreview;
void main() {
    float depth = texture(uShadowPreview, uv).r;
    outColor = vec4(vec3(depth), 1.0);
}
