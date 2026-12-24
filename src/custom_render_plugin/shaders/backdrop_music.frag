#version 450
// back_colours1.fpo, ported from Nagare (MIT, see ../NAGARE-LICENSE.txt).
layout(std140, binding = 0) uniform Constants {
    vec4 clocks;  // x: day
    vec4 mixes;   // z: alpha
};
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 colour;

void main() {
    float u = uv.x;
    float v = 1.0 - uv.y;
    float far = exp(-0.5 * ((u - 1.5) * (u - 1.5) + (v - 1.5) * (v - 1.5)));
    float low = (u - 0.4) * (u - 0.4) / 6.0 + (v - 0.1) * (v - 0.1);
    float pulse = 1.0 + 0.5 * cos(clocks.x);
    vec3 c = vec3(0.4 * exp(-0.4 * (1.0 - v)) + 0.6 * exp(-16.0 * pulse * low) + 0.375 * far,
                  0.3 * exp(-0.2 * (1.0 - v)) + 0.25 * exp(-12.0 * low) + 0.3 * far,
                  0.5 * exp(-0.1 * (1.0 - v)) + 0.45 * exp(-8.0 * low) + 0.6 * far);
    float e = exp(2.0 * clamp(2.5 * (v - 0.2 * u - 0.4), -10.0, 10.0));
    colour = vec4(c * 0.4 * (1.0 + (e - 1.0) / (e + 1.0)), mixes.z);
}
