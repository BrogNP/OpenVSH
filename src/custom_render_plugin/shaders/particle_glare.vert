#version 450
#extension GL_GOOGLE_include_directive : require
// A sprite facing the camera that only grows while the flake mirrors the light.
#include "particle_vertex.glsl"

void main() {
    Record record = records[gl_InstanceIndex];
    vec2 corner = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1);
    vec3 p = record.position.xyz;
    vec4 q = normalize(record.rotation);
    Lens l = LensAt(p);
    vec3 n = AxisZ(q);
    vec3 h = normalize(normalize(spot.xyz - p) + l.view);
    float glint = pow(max(abs(dot(n, h)), 1e-10), light.w);
    vec2 c = corner - 0.5;
    vec3 world = p + (AxisX(kFrontFacing) * c.x + AxisY(kFrontFacing) * c.y) * (l.size * glare.y * glint);
    gl_Position = Project(world);
    alpha = Opacity(p, record.position.w, l, AxisZ(kFrontFacing));
    uv = corner;
    blur_amounts = vec2(l.nearCurve, l.farCurve);
    normal = n;
    world_position = world;
}
