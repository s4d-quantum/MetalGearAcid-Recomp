#version 450

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 out_color;

layout(set = 0, binding = 0) uniform sampler2D uSource;
layout(set = 0, binding = 1) uniform sampler2D uAux;

layout(push_constant) uniform PostParams {
    vec4 texel_size;   // (1/w, 1/h, w, h)
    vec4 source_size;  // (1/480, 1/272, 480, 272)
    vec4 params;       // x = strength (1.0 for custom passes), w = frame index
} uPost;

void main() {
    vec3 color = texture(uSource, uv).rgb;
    vec2 centered = uv * 2.0 - 1.0;
    float dist2 = dot(centered, centered);
    float vignette = clamp(1.0 - 0.35 * dist2, 0.25, 1.0);
    out_color = vec4(color * vignette, 1.0);
}
