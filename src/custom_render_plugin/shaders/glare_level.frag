#version 450
// One blurred level's share of the glare.
layout(std140, binding = 0) uniform Constants {
    vec4 weight;  // x
};
layout(binding = 1) uniform sampler2D level;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 colour;

void main() { colour = vec4(texture(level, uv).rgb * weight.x, 0.0); }
