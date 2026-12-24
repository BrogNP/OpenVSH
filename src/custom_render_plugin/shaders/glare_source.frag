#version 450
// GlareSourcePre.fpo, ported from Nagare (MIT, see ../NAGARE-LICENSE.txt):
// the screen by the mask in its alpha.
layout(binding = 1) uniform sampler2D screen;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 colour;

void main() {
    vec4 texel = texture(screen, uv);
    colour = vec4(texel.rgb * texel.a * 8.0, 0.0);
}
