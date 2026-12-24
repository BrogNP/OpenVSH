// What particles_quads.vpo and particles_second.vpo share, ported from Nagare
// (MIT, see ../NAGARE-LICENSE.txt).
#include "particle_constants.glsl"

struct Record {
    vec4 position;  // w: opacity through the particle's life
    vec4 rotation;
};
layout(std430, binding = 5) readonly buffer Records {
    Record records[];
};
layout(location = 0) out vec2 uv;
layout(location = 1) out vec2 blur_amounts;
layout(location = 2) out float alpha;
layout(location = 3) out vec3 normal;
layout(location = 4) out vec3 world_position;

const vec3 kLifeMin = vec3(-10.0, -10.0, -12.0);
const vec3 kLifeMax = vec3(10.0, 10.0, 7.0);
const vec4 kFrontFacing = vec4(0.0, 0.0, 0.0, 1.0);

vec3 AxisX(vec4 q) {
    return vec3(1.0 - 2.0 * (q.y * q.y + q.z * q.z), 2.0 * (q.x * q.y + q.w * q.z), 2.0 * (q.x * q.z - q.w * q.y));
}
vec3 AxisY(vec4 q) {
    return vec3(2.0 * (q.x * q.y - q.w * q.z), 1.0 - 2.0 * (q.x * q.x + q.z * q.z), 2.0 * (q.y * q.z + q.w * q.x));
}
vec3 AxisZ(vec4 q) {
    return vec3(2.0 * (q.x * q.z + q.w * q.y), 2.0 * (q.y * q.z - q.w * q.x), 1.0 - 2.0 * (q.x * q.x + q.y * q.y));
}
float Ramp(float x, float a, float b) { return clamp((x - a) / (b - a), 0.0, 1.0); }

struct Lens {
    vec3 view;        // unit vector to the eye
    float nearBlur;   // 1 up to the near focus, 0 past its end
    float farBlur;    // 0 up to the far focus, 1 past its end
    float nearCurve;
    float farCurve;
    float size;       // world size of the quad
    float apparent;   // angular size, as a fraction of the field of view
    float band;       // opacity dip just in front of the far focus
    float bandAlign;  // the turn to face the camera that the dip hides
};

Lens LensAt(vec3 p) {
    Lens l;
    vec3 toEye = vec3(0.0, 0.0, spot.w) - p;
    float dist = length(toEye);
    l.view = toEye / dist;
    l.nearBlur = 1.0 - Ramp(dist, focus.x, focus.y);
    l.farBlur = Ramp(dist, focus.z, focus.w);
    l.nearCurve = pow(max(l.nearBlur, 1e-10), focus_curves.x);
    l.farCurve = pow(max(l.farBlur, 1e-10), focus_curves.y);
    l.size = mix(mix(particle_size.x, particle_size.y, l.nearCurve), particle_size.z, l.farCurve);
    l.apparent = 2.0 * atan(l.size / dist) / focus_curves.z;
    float ff = focus.z;
    l.band = 1.0 + Ramp(dist, ff - 0.2, ff) - Ramp(dist, ff - 0.6, ff - 0.4);
    l.bandAlign = Ramp(dist, ff - 0.4, ff - 0.2);
    return l;
}

float Opacity(vec3 p, float life, Lens l, vec3 quadNormal) {
    vec3 wall = min(p - kLifeMin, kLifeMax - p);
    float s = clamp(5.0 * min(min(wall.x, wall.y), wall.z), 0.0, 1.0);
    float wallFade = s * s * (3.0 - 2.0 * s);
    float facing = 1.0 - pow(max(1.0 - abs(dot(l.view, quadNormal)), 1e-10), transparency.x);
    float farDark = clamp(l.farBlur * l.apparent * darkness.y, 0.0, 1.0);
    float nearDark = clamp(l.nearBlur * l.apparent * darkness.x, 0.0, 1.0);
    return facing * transparency.y * life * l.band * (1.0 - farDark) * (1.0 - nearDark) * wallFade;
}

vec4 Project(vec3 world) {
    float z = world.z - spot.w;
    vec4 clip = vec4(world.x * projection.x, world.y * projection.y, z * projection.z + projection.w, -z);
    return vec4(clip.x, -clip.y, (clip.z + clip.w) * 0.5, clip.w);
}
