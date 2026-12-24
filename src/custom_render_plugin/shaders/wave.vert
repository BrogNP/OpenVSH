#version 450
// lines1.vpo, ported from Nagare (MIT, see ../NAGARE-LICENSE.txt).
struct Vertex {
    vec4 position;  // clip space as OpenGL has it
    vec4 normal;
};
layout(std430, binding = 5) readonly buffer Mesh {
    Vertex mesh[];
};
layout(std140, binding = 0) uniform Constants {
    vec4 look;     // mipmap bias, brightness, fresnel
    vec4 stripes;  // spacing, thinness
};
layout(location = 0) out vec2 stripe;
layout(location = 1) out vec4 params;

const int kSide = 128;

// Fades the surface out over its first and last cells.
float Edge(int i) { return min(1.0, 10.0 * float(min(i, kSide - 1 - i)) / float(kSide - 1)); }

void main() {
    // One strip between two neighbouring lines per instance.
    int along = gl_VertexIndex >> 1;
    int line = gl_InstanceIndex + (gl_VertexIndex & 1);
    Vertex v = mesh[line * kSide + along];

    float scale = inversesqrt(max(dot(v.position.xyz, v.position.xyz), 1e-10));
    vec3 eye = v.position.xyz * scale;
    vec3 n = v.normal.xyz * inversesqrt(max(dot(v.normal.xyz, v.normal.xyz), 1e-10));
    // How large a cell is on the screen.
    float size = abs(dot(eye, v.normal.xyz)) * scale * look.x;
    stripe = vec2(float(line) / float(kSide - 1), size);
    params = vec4(look.z * size, look.y * size, abs(dot(eye, n)) * size, Edge(along) * Edge(line));
    gl_Position = vec4(v.position.x, -v.position.y, (v.position.z + v.position.w) * 0.5, v.position.w);
}
