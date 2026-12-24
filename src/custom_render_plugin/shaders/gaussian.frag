#version 450
// Gaussian.fpo, ported from Nagare (MIT, see ../NAGARE-LICENSE.txt).
layout(std140, binding = 0) uniform Constants {
    vec4 weights[8];  // from the centre outwards, one per channel
    vec4 offset;      // xy: one texel along the axis
};
layout(binding = 1) uniform sampler2D source;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 colour;

void main() {
    vec3 sum = texture(source, uv).rgb * weights[0].rgb;
    for (int k = 1; k < 8; ++k) {
        vec2 away = offset.xy * float(k);
        sum += (texture(source, uv + away).rgb + texture(source, uv - away).rgb) * weights[k].rgb;
    }
    colour = vec4(sum, 0.0);
}
