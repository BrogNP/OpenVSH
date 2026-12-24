// The console's shader parameters. Matches IconConstants in icon_renderer.cpp.
layout(std140, binding = 0) uniform Constants {
    vec4 packed_light[4];  // rows hold diffuse, specular 1, specular 2 and environment
                           // gain in x; light 1 in y and light 2 in z, with powers last
    vec4 changing_colour;  // w: mix
    vec4 ambient;          // w: opacity
    vec4 exposure;         // x
    vec4 refract_params;   // rgb: offsets, w: tint power / 10
    vec4 eye;              // icon relative to the camera; w: size
    vec4 env_rot;          // cos, sin, brightness
    vec4 shadow;           // strength, x, y
    vec4 luminance[3];     // x, y: roots, z: coefficient
    vec4 rect;             // centre and size in clip space, y up
    vec4 background_ratio; // xy: output size over captured size; z: mip bias
};
