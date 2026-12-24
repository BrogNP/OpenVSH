#version 450
// lib/glutils/CookieCutter.fpo: a square cut out of the screen.
layout(std140, binding = 0) uniform Constants {
    vec4 transform;  // offset, then scale
};
layout(binding = 1) uniform sampler2D screen;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 colour;

void main() { colour = texture(screen, uv * transform.zw + transform.xy); }
