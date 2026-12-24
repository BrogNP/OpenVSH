#version 450
#extension GL_GOOGLE_include_directive : require
// Port of lib/icons/icons_no_ss.fpo from icons.qrc, the variant the console uses
// above 720 lines. Numbers in comments are instruction offsets in that program.
#include "icon_constants.glsl"

layout(binding = 1) uniform sampler2D normal_map;  // rg: normal, b: soft shape, a: shape
layout(binding = 2) uniform sampler2D diffuse_map;
layout(binding = 3) uniform sampler2D env_map;
layout(binding = 4) uniform sampler2D background_map;

layout(location = 0) in vec2 uv0;
layout(location = 1) in vec2 uv1;
layout(location = 0) out vec4 colour;

// LIF: the specular term exists only where the light reaches.
float Specular(float diffuse, float n_dot_h, float power) {
    return diffuse > 0.0 && n_dot_h > 0.0 ? pow(n_dot_h, power) : 0.0;
}

void main() {
    // 0-9: the icon's shape, and its shadow from an offset copy.
    float bias = background_ratio.z;
    vec4 texel = texture(normal_map, uv0, bias);
    float shadow_shape = texture(normal_map, uv0 + shadow.yz, bias).b;

    // 10-41: surface normal, and how far it bends the background.
    vec2 from_centre = uv0 - 0.5;
    vec3 n;
    n.xy = 2.0 * (texel.rg - 0.5);
    n.z = sqrt(abs(1.0 - dot(n.xy, n.xy)));
    vec2 bend = 2.0 * from_centre * exp(-2.0 * abs(2.0 * from_centre)) + n.xy * n.z;
    vec3 behind = vec3(texture(background_map, uv1 + bend * refract_params.x).r,
                       texture(background_map, uv1 + bend * refract_params.y).g,
                       texture(background_map, uv1 + bend * refract_params.z).b);

    // 25-63: both lights and the reflection.
    vec3 light1 = vec3(packed_light[0].y, packed_light[1].y, packed_light[2].y);
    vec3 light2 = vec3(packed_light[0].z, packed_light[1].z, packed_light[2].z);
    vec3 view = normalize(eye.xyz - vec3(from_centre * eye.w, 0.0));
    float diffuse1 = max(dot(n, light1), 0.0);
    float diffuse2 = max(dot(n, light2), 0.0);
    float n_dot_h1 = max(dot(n, normalize(light1 + view)), 0.0);
    float n_dot_h2 = max(dot(n, normalize(view + light2)), 0.0);
    vec3 reflected = view - n * 2.0 * dot(n, view);

    // 65-101: environment, looked up with a slowly turning reflection.
    vec2 turned = vec2(-reflected.x * env_rot.x + reflected.y * env_rot.y,
                       -reflected.x * env_rot.y - reflected.y * env_rot.x);
    vec3 env = texture(env_map, turned * 0.5 + 0.5).rgb * clamp(-reflected.z, 0.0, 1.0);

    // 82-109: edges take less of the background's colour.
    float tint = pow(n.z, refract_params.w * 10.0) / 3.0 + 2.0 / 3.0;
    vec3 glass = 1.0 + behind * tint - tint;

    // 111-165: remap brightness only, in YCbCr.
    float y = dot(glass, vec3(0.299072, 0.586914, 0.114014));
    float cb = dot(glass, vec3(-0.168945, -0.331055, 0.5));
    float cr = dot(glass, vec3(0.5, -0.418945, -0.0809937));
    vec3 roots1 = vec3(luminance[0].x, luminance[1].x, luminance[2].x);
    vec3 roots2 = vec3(luminance[0].y, luminance[1].y, luminance[2].y);
    vec3 scale = vec3(luminance[0].z, luminance[1].z, luminance[2].z);
    y += dot((y - roots1) * (y - roots2), scale);
    vec3 rgb = y + cb * vec3(0.0, -0.343994, 1.77246) + cr * vec3(1.40234, -0.713867, 0.0);

    // 146-173: light it, then mix in the colour for the time and month.
    vec3 lit = texture(diffuse_map, uv0).rgb * (diffuse1 + diffuse2) * packed_light[0].x;
    rgb *= lit + ambient.rgb;
    rgb = mix(rgb, changing_colour.rgb, changing_colour.w);

    // 175-185: highlights.
    float specular = Specular(diffuse1, n_dot_h1, packed_light[3].y) * packed_light[1].x +
                     Specular(diffuse2, n_dot_h2, packed_light[3].z) * packed_light[2].x;
    rgb += env * packed_light[3].x + specular;

    // 137-192: put it over the background, with a shadow that fades at the edges.
    vec2 edge = clamp((abs(from_centre) - 0.370117) * 7.69925, 0.0, 1.0);
    edge = 1.0 - edge * edge * (3.0 - 2.0 * edge);
    float shade = clamp(shadow_shape * edge.x * edge.y - texel.a, 0.0, 1.0) * shadow.x;
    vec3 background = texture(background_map, uv1).rgb;
    rgb = mix(background, rgb, texel.a) - shade;

    // 193-208: exposure.
    colour.rgb = (1.0 - exp(-rgb * exposure.x)) * env_rot.z;
    colour.a = clamp(texel.a + shade, 0.0, 1.0) * ambient.w;

    // 8-9, moved to the end so that texture lookups keep their derivatives.
    if (texel.a == 0.0 && shadow_shape == 0.0) discard;
}
