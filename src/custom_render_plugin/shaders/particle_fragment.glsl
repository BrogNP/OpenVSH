// What particles_quads.fpo and particles_second.fpo share, ported from Nagare
// (MIT, see ../NAGARE-LICENSE.txt).
#include "particle_constants.glsl"

layout(binding = 1) uniform sampler2D iridescent_map;
layout(location = 0) in vec2 uv;
layout(location = 1) in vec2 blur_amounts;
layout(location = 2) in float alpha;
layout(location = 3) in vec3 normal;
layout(location = 4) in vec3 world_position;
layout(location = 0) out vec4 colour;

// Thin-film colour, looked up by the flake's normal as the camera sees it. color_control,
// the last word of _LightPack, takes it from white to the texture's colour.
vec3 Iridescence() {
    vec3 c = texture(iridescent_map, normal.xy * 0.5 + 0.5).rgb;
    return pow(mix(vec3(1.0), c, darkness.w), vec3(darkness.z));
}

float LightDistance() { return length(spot.xyz - world_position); }

float Specular() {
    vec3 l = normalize(spot.xyz - world_position);
    vec3 v = normalize(vec3(0.0, 0.0, spot.w) - world_position);
    return pow(abs(dot(normal, normalize(l + v))), light.w);
}

float Attenuation() {
    float d = LightDistance();
    return attenuation.x + (attenuation.y + attenuation.z * d) * d;
}
