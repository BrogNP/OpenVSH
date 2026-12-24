// What both particle programs read. Matches ParticleConstants in scene_renderer.cpp.
layout(std140, binding = 0) uniform Constants {
    vec4 projection;     // clip = (x p.x, y p.y, z p.z + p.w, -z), z from the eye
    vec4 spot;           // position; w: z of the eye, which is on the axis
    vec4 attenuation;    // constant, linear and quadratic
    vec4 light;          // lambert, specular, exposure, specular power
    vec4 focus;          // near focus, its end, far focus, its end (distance to the eye)
    vec4 focus_curves;   // near and far blur exponents, vertical field of view
    vec4 particle_size;  // in focus, nearest, farthest
    vec4 darkness;       // near, far, iridescence exponent, colour control
    vec4 near_control;   // size align, near fuzziness, near align; w: brightness
    vec4 transparency;   // fresnel exponent, global alpha
    vec4 glare;          // strength, scale, falloff exponent, falloff rate
};
