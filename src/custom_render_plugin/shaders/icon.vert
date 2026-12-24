#version 450
#extension GL_GOOGLE_include_directive : require
// Port of lib/icons/quad.vpo.
#include "icon_constants.glsl"

layout(location = 0) out vec2 uv0;
layout(location = 1) out vec2 uv1;

void main() {
    // Bottom to top, like the stored textures.
    uv0 = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1);
    vec2 position = rect.xy + (uv0 - 0.5) * rect.zw;  // y up
    uv1 = ((position - rect.xy) * background_ratio.xy + 1.0) * 0.5;
    gl_Position = vec4(position.x, -position.y, 0.0, 1.0);
}
