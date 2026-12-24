#version 450
#extension GL_GOOGLE_include_directive : require
#include "sce01.glsl"

layout(location = 0) out vec3 out_world;
layout(location = 1) out vec2 out_uv;

void main() {
    vec2 ab = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1);
    out_world = world[0].xyz + ab.x * world[1].xyz + ab.y * world[2].xyz;
    out_uv = uv[0].xy + ab.x * uv[1].xy + ab.y * uv[2].xy;
    gl_Position = clip[0] + ab.x * clip[1] + ab.y * clip[2];
    gl_Position.y = -gl_Position.y;
    gl_Position.z = 0.5 * gl_Position.w;  // nothing is clipped by depth
}
