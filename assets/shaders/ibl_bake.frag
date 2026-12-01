#version 410 core
in vec2 uv;
layout(location = 0) out vec4 result;
uniform sampler2D uPanorama;
uniform samplerCube uEnvironment;
uniform int uPass, uFace, uSamples;
uniform float uRoughness, uSourceSize;

const float PI = 3.141592653589793;

// Inverse of OpenGL's cube face lookup, with T increasing from the bottom.
vec3 faceDirection(vec2 st) {
    if (uFace == 0) return normalize(vec3(1, -st.y, -st.x));
    if (uFace == 1) return normalize(vec3(-1, -st.y, st.x));
    if (uFace == 2) return normalize(vec3(st.x, 1, st.y));
    if (uFace == 3) return normalize(vec3(st.x, -1, -st.y));
    if (uFace == 4) return normalize(vec3(st.x, -st.y, 1));
    return normalize(vec3(-st.x, -st.y, -1));
}

vec2 hammersley(int i) {
    uint bits = uint(i);
    bits = (bits << 16u) | (bits >> 16u);
    bits = ((bits & 0x55555555u) << 1u) | ((bits & 0xAAAAAAAAu) >> 1u);
    bits = ((bits & 0x33333333u) << 2u) | ((bits & 0xCCCCCCCCu) >> 2u);
    bits = ((bits & 0x0F0F0F0Fu) << 4u) | ((bits & 0xF0F0F0F0u) >> 4u);
    bits = ((bits & 0x00FF00FFu) << 8u) | ((bits & 0xFF00FF00u) >> 8u);
    return vec2(float(i) / float(uSamples), float(bits) * 2.3283064365386963e-10);
}

vec3 spherical(float phi, float cosine, float sine) {
    return vec3(cos(phi) * sine, sin(phi) * sine, cosine);
}

// Importance-sample GGX half vectors, preserving alpha=rEff².
vec3 sampleGGX(vec2 xi, float alpha) {
    float a2 = alpha * alpha;
    float d = (1.0 - xi.y) + a2 * xi.y;
    return spherical(2.0 * PI * xi.x, sqrt((1.0 - xi.y) / d), sqrt(a2 * xi.y / d));
}

float sourceLod(float pdf) {
    float texelAngle = 4.0 * PI / (6.0 * uSourceSize * uSourceSize);
    return max(0.0, -0.5 * log2(float(uSamples) * pdf * texelAngle));
}

vec3 convolve(vec3 n, bool diffuse) {
    vec3 axis = abs(n.z) < .999 ? vec3(0,0,1) : vec3(1,0,0);
    vec3 t = normalize(cross(axis,n));
    mat3 basis = mat3(t, cross(n,t), n);
    vec3 sum = vec3(0);
    float weights = 0.0;
    float alpha = uRoughness * uRoughness;
    for (int i = 0; i < uSamples; ++i) {
        vec2 xi = hammersley(i);
        if (diffuse) {
            vec3 l = spherical(2.0*PI*xi.x, sqrt(1.0-xi.y), sqrt(xi.y));
            sum += textureLod(uEnvironment, basis*l, sourceLod(l.z/PI)).rgb;
            weights += 1.0;
        } else {
            vec3 h = sampleGGX(xi, alpha);
            vec3 l = 2.0 * h.z * h - vec3(0,0,1); // V=N in the prefilter.
            if (l.z <= 0.0) continue;
            float a2 = alpha*alpha;
            float d = dot(h.xy,h.xy) + a2*h.z*h.z;
            float pdf = a2 / (4.0*PI*d*d); // D*nh/(4*vh) with V=N.
            sum += l.z * textureLod(uEnvironment, basis*l, sourceLod(pdf)).rgb;
            weights += l.z;
        }
    }
    return sum / weights;
}

vec2 integrateLut() {
    float nv = uv.x;
    float r = clamp(uv.y, .1, 1.0);
    float alpha = r*r, a2 = alpha*alpha;
    vec3 v = vec3(sqrt(1.0-nv*nv),0,nv);
    vec2 integral = vec2(0);
    for (int i = 0; i < uSamples; ++i) {
        vec3 h = sampleGGX(hammersley(i),alpha);
        float vh = max(dot(v,h),0.0);
        vec3 l = 2.0*vh*h-v;
        if (l.z <= 0.0) continue;
        float nl = l.z;
        float smith = 0.5 / (nl*sqrt(a2+(1.0-a2)*nv*nv) + nv*sqrt(a2+(1.0-a2)*nl*nl));
        float weight = 4.0*smith*nl*vh/h.z;
        float fc = pow(clamp(1.0-vh,0.0,1.0),5.0);
        integral += vec2(1.0-fc,fc)*weight;
    }
    return integral / float(uSamples);
}

void main() {
    vec3 n = faceDirection(uv*2.0-1.0);
    if (uPass == 0) {
        vec2 latlong = vec2(.5 + atan(n.z,n.x)/(2.0*PI), acos(clamp(n.y,-1.0,1.0))/PI);
        result = vec4(textureLod(uPanorama,latlong,0.0).rgb,1);
    } else if (uPass == 3) {
        result = vec4(integrateLut(),0,1);
    } else {
        result = vec4(convolve(n, uPass == 1), 1);
    }
}
