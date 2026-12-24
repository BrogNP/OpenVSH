layout(set = 0, binding = 0) uniform Constants {
    // A point of the plane is x[0] + a * x[1] + b * x[2].
    vec4 clip[3];
    vec4 world[3];
    vec4 uv[3];
    vec4 eye;
    vec4 normal;  // w: the actor's alpha
    vec4 light;
    vec4 light_color;
    vec4 attenuation;  // constant, linear, quadratic
    vec4 ambient;
};
