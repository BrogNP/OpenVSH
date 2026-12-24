#version 450
// A textured rectangle. Same corners and texture coordinates as PAF's
// (vsh.elf 0x6FADD0).
layout(std140, binding = 0) uniform Constants {
    vec4 rect;  // centre, then size, in clip space with y up
    vec4 colour;
};
layout(location = 0) out vec2 uv;

void main() {
    uv = vec2(gl_VertexIndex >> 1, gl_VertexIndex & 1);
    vec2 position = rect.xy + vec2(uv.x - 0.5, 0.5 - uv.y) * rect.zw;
    gl_Position = vec4(position.x, -position.y, 0.0, 1.0);
}
