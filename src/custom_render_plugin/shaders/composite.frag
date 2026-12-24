#version 450
#extension GL_GOOGLE_include_directive : require
// LinesController.fpo, ported from Nagare (MIT, see ../NAGARE-LICENSE.txt):
// the backdrop plus the wave's light, through the tone curve. Alpha is the glare's mask.
#include "noise.glsl"
layout(std140, binding = 0) uniform Constants {
    vec4 colour1;  // top
    vec4 colour2;  // bottom
    vec4 colour3;  // left
    vec4 colour4;  // right
    vec4 tone;     // exposure, 1 / white level squared, glare threshold, gamma
    vec4 pixel;    // xy: one over the size of the screen
};
layout(binding = 1) uniform sampler2D back;
layout(binding = 2) uniform sampler2D wave;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 colour;

vec3 Tone(vec3 x) { return x * (1.0 + x * tone.y) / (1.0 + x); }

void main() {
    vec3 behind = texture(back, uv).rgb * mix(colour1.rgb, colour2.rgb, uv.y);
    // The wave's light in its two parts, read a quarter of a pixel up and right.
    vec2 code = texture(wave, uv + vec2(0.25, -0.25) * pixel.xy).rg;
    float light = code.r * 0.03125 + code.g * 0.5;
    vec3 lit = behind + light * mix(colour3.rgb, colour4.rgb, uv.x);
    // The firmware reads the curve from a table of 128 texels, half a texel short.
    vec3 x = tone.x * (16.0 / 127.0) * clamp(lit * 8.0 - 0.5, 0.0, 127.0);
    float top = Tone(vec3(max(x.r, max(x.g, x.b)))).r;
    float mask = top > 0.0 ? (top - tone.z) * top / (8.0 * min(top, 1.0)) : 0.0;
    colour = vec4(tone.w * Tone(x) + Noise(), mask);
}
