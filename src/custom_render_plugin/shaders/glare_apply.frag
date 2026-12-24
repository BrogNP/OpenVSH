#version 450
#extension GL_GOOGLE_include_directive : require
// ToneApplyDisplay.fpo, ported from Nagare (MIT, see ../NAGARE-LICENSE.txt).
#include "noise.glsl"
layout(binding = 1) uniform sampler2D glare;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 colour;

void main() { colour = vec4(clamp(texture(glare, uv).rgb - Noise(), 0.0, 1.0), 0.0); }
