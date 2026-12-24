#version 450
// back_colours_cpy.fpo and Copy.fpo.
layout(binding = 1) uniform sampler2D source;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 colour;

void main() { colour = texture(source, uv); }
