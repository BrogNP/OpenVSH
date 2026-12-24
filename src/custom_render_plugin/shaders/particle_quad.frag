#version 450
#extension GL_GOOGLE_include_directive : require
// Lit and exposed, on a disc that widens and softens with blur.
#include "particle_fragment.glsl"

void main() {
    vec3 l = normalize(spot.xyz - world_position);
    vec3 reflected = (abs(dot(normal, l)) * light.x + Specular() * light.y * Iridescence()) / Attenuation();
    vec3 exposed = 1.0 - exp(-light.z * reflected);
    float blur = clamp(blur_amounts.x + blur_amounts.y, 0.0, 1.0);
    float rho = length(uv * 2.0 - 1.0);
    float e = clamp((rho - (0.45 - 0.6345 * blur)) / (0.1 + 1.269 * blur), 0.0, 1.0);
    float disc = 1.0 - e * e * (3.0 - 2.0 * e);
    float fuzz = mix(0.85, near_control.y, blur_amounts.x);
    float shape = disc + blur * (1.0 - disc - exp(-disc * fuzz));
    vec3 lit = exposed * (shape * alpha);
    colour = vec4(lit * near_control.w, lit.r);
}
