#version 450
// Covers the target. uv starts at its first row, which for the screen is the top.
layout(location = 0) out vec2 uv;

void main() {
    uv = vec2(gl_VertexIndex >> 1, gl_VertexIndex & 1);
    gl_Position = vec4(uv * 2.0 - 1.0, 0.0, 1.0);
}
