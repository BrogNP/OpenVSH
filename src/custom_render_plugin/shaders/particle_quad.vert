#version 450
#extension GL_GOOGLE_include_directive : require
// The flake itself, turned towards the camera as it grows or blurs.
#include "particle_vertex.glsl"

void main() {
    Record record = records[gl_InstanceIndex];
    vec2 corner = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1);
    vec3 p = record.position.xyz;
    vec4 q = normalize(record.rotation);
    Lens l = LensAt(p);
    float align = clamp(l.apparent * near_control.x + l.nearCurve * near_control.z + l.bandAlign, 0.0, 1.0);
    vec4 qa = normalize(q + align * (kFrontFacing - q));
    vec2 c = corner - 0.5;
    vec3 world = p + (AxisX(qa) * c.x + AxisY(qa) * c.y) * l.size;
    gl_Position = Project(world);
    alpha = Opacity(p, record.position.w, l, AxisZ(qa));
    uv = corner;
    blur_amounts = vec2(l.nearCurve, l.farCurve);
    normal = AxisZ(q);
    world_position = world;
}
