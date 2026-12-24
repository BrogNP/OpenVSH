#version 450
#extension GL_GOOGLE_include_directive : require
// The highlight only, falling off sharply from the centre.
#include "particle_fragment.glsl"

void main() {
    float rho = min(length(uv * 2.0 - 1.0), 1.0);
    float falloff = exp(-glare.w * pow(rho, glare.z));
    vec3 reflected = Specular() * light.y * Iridescence() / Attenuation();
    vec3 exposed = (1.0 - exp(-light.z * reflected)) * alpha;
    colour = vec4(exposed * near_control.w * falloff * glare.x, exposed.r);
}
