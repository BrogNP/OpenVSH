#version 450
// lines1.fpo, ported from Nagare (MIT, see ../NAGARE-LICENSE.txt).
layout(std140, binding = 0) uniform Constants {
    vec4 look;
    vec4 stripes;  // spacing, thinness
};
layout(binding = 1) uniform sampler2D stripe_table;
layout(binding = 2) uniform sampler2D fresnel_table;
layout(binding = 3) uniform sampler2D encode_table;
layout(location = 0) in vec2 stripe;
layout(location = 1) in vec4 params;
layout(location = 0) out vec4 colour;

void main() {
    // At THINNESS 1, the default, the console divides 0 by 0 and reads the first column.
    float span = 1.0 - stripes.y;
    float x = span > 0.0 ? clamp(fract(stripe.x * stripes.x) - stripes.y, 0.0, 1.0) / span : 0.0;
    float profile = textureLod(stripe_table, vec2(x, stripe.y), 0.0).r;
    vec2 fresnel = texture(fresnel_table, params.zw).rg;
    float light = (fresnel.x * params.x + fresnel.y * params.y * profile) * params.w;
    // Written as a fine and a coarse part, so that 8 bits a channel are enough.
    int n = int(clamp(floor(light * 4096.0), 0.0, 4095.0));
    colour = vec4(texelFetch(encode_table, ivec2(n % 64, n / 64), 0).rg, 0.0, 0.0);
}
