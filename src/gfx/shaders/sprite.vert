#version 450
// A textured rectangle. Same corners and texture coordinates as PAF's
// (vsh.elf 0x6FADD0).
layout(std140, binding = 0) uniform Constants {
    vec4 centre;  // in clip space with y up, like the axes
    vec4 axes;    // from left to right, then from bottom to top
    vec4 colour;
    vec4 region;  // of the texture: offset, then scale
};
layout(location = 0) out vec2 uv;

void main() {
    vec2 corner = vec2(gl_VertexIndex >> 1, gl_VertexIndex & 1);
    uv = region.xy + corner * region.zw;
    vec2 position = centre.xy + (corner.x - 0.5) * axes.xy + (0.5 - corner.y) * axes.zw;
    gl_Position = vec4(position.x, -position.y, 0.0, 1.0);
}
