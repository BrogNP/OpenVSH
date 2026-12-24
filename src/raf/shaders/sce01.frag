#version 450
#extension GL_GOOGLE_include_directive : require
// Port of raf.sprx's sce01.fpo, by way of Nagare's bootlogo.rs.
#include "sce01.glsl"

layout(set = 0, binding = 1) uniform sampler2D color_map;
layout(location = 0) in vec3 in_world;
layout(location = 1) in vec2 in_uv;
layout(location = 0) out vec4 color;

// The material raf.sprx binds, as captured.
const float kSpecular = 0.7;
const float kPower = 40.0;

// _DiffuseWarp, a ramp of 64 texels: i / 63 in 255ths, rounded down.
float ramp_texel(float i) {
    return floor(clamp(i, 0.0, 63.0) * 255.0 / 63.0) / 255.0;
}

float diffuse_warp(float x) {
    float p = clamp(x, 0.0, 1.0) * 64.0 - 0.5;
    float i = floor(p);
    return mix(ramp_texel(i), ramp_texel(i + 1.0), p - i);
}

// Linear filtering that wraps, as raf.sprx sets it. The renderer's sampler
// clamps, and the logo is stored upside down with v running from 0 to -1.
float wrapped_texel(vec2 uv) {
    ivec2 size = textureSize(color_map, 0);
    vec2 at = uv * vec2(size) - 0.5;
    ivec2 corner = ivec2(floor(at));
    vec2 f = at - vec2(corner);
    float texels[4];
    for (int i = 0; i < 4; ++i) {
        ivec2 p = corner + ivec2(i & 1, i >> 1);
        p -= size * ivec2(floor(vec2(p) / vec2(size)));
        texels[i] = texelFetch(color_map, p, 0).r;
    }
    return mix(mix(texels[0], texels[1], f.x), mix(texels[2], texels[3], f.x), f.y);
}

void main() {
    vec3 to_light = light.xyz - in_world;
    float distance2 = dot(to_light, to_light);
    float distance1 = sqrt(distance2);
    vec3 view = normalize(eye.xyz - in_world);
    float wrapped = dot(normal.xyz, to_light) / distance1 * 0.5 + 0.5;
    float diffuse = diffuse_warp(wrapped * wrapped);
    vec3 reflected = view - 2.0 * dot(view, normal.xyz) * normal.xyz;
    float facing = max(-dot(view, reflected), 0.0);
    float specular = facing > 0.0 ? exp2(log2(facing) * kPower) : 0.0;
    float fade = attenuation.x + attenuation.y * distance1 + attenuation.z * distance2;

    float texel = wrapped_texel(in_uv);
    vec3 lit = (texel * (light_color.rgb * diffuse + ambient.rgb) + specular * kSpecular) / fade;
    color = vec4(vec3(1.0),
                 clamp((lit.r + lit.g + lit.b) / 3.0, 0.0, 1.0) * texel * normal.w);
}
