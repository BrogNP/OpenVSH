// The frame's dither, 32 x 32 bytes repeated over the screen. An eighth of it is
// added before the glare and taken away with it.
layout(std430, binding = 5) readonly buffer NoiseData {
    uint noise_bytes[256];
};

float Noise() {
    uvec2 at = uvec2(gl_FragCoord.xy) & 31u;
    uint texel = at.y * 32u + at.x;
    uint value = noise_bytes[texel >> 2] >> ((texel & 3u) * 8u) & 255u;
    return float(value) / 255.0 * 0.125;
}
