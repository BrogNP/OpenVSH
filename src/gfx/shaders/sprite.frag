#version 450
layout(std140, binding = 0) uniform Constants {
    vec4 centre;
    vec4 axes;
    vec4 colour;
    vec4 region;
};
layout(binding = 1) uniform sampler2D image;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 result;

void main() { result = texture(image, uv) * colour; }
