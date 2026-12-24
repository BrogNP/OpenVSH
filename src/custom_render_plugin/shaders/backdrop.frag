#version 450
// back_colours0.fpo, ported from Nagare (MIT, see ../NAGARE-LICENSE.txt).
layout(std140, binding = 0) uniform Constants {
    vec4 clocks;  // day, night, month, NIGHT WHIT BIAS
    vec4 mixes;   // x: night to day, z: alpha
};
layout(binding = 1) uniform sampler2D day1_map;  // this month and the next
layout(binding = 2) uniform sampler2D day2_map;
layout(binding = 3) uniform sampler2D night1_map;
layout(binding = 4) uniform sampler2D night2_map;
layout(location = 0) in vec2 screen_uv;
layout(location = 0) out vec4 colour;

// The textures are read through a quintic step across each of their 64 x 32 texels.
vec2 SmoothCoord(vec2 uv) {
    vec2 size = vec2(64.0, 32.0);
    vec2 t = uv * size + 0.5;
    vec2 i = floor(t);
    vec2 f = t - i;
    return (i + f * f * f * (f * (f * 6.0 - 15.0) + 10.0) - 0.5) / size;
}

vec3 RgbToHsv(vec3 c) {
    float mx = max(c.r, max(c.g, c.b));
    float mn = min(c.r, min(c.g, c.b));
    if (mx == mn) return vec3(0.0, 0.0, mx);
    vec3 d = (mx - c) / (6.0 * (mx - mn)) + 0.5;
    float h;
    if (c.r == mx) h = d.b - d.g;
    else if (c.g == mx) h = 1.0 / 3.0 + d.r - d.b;
    else h = 2.0 / 3.0 + d.g - d.r;
    if (h < 0.0) h += 1.0;
    if (h > 1.0) h -= 1.0;
    return vec3(h, (mx - mn) / mx, mx);
}

vec3 HsvToRgb(vec3 hsv) {
    float v = hsv.z;
    float s = hsv.y;
    if (s == 0.0) return vec3(v);
    float h6 = clamp(hsv.x - 0.0001, 0.0, 1.0) * 6.0;
    float f = fract(h6);
    float p = v * (1.0 - s);
    float q = v * (1.0 - s * f);
    float t = v * (1.0 - s * (1.0 - f));
    if (h6 < 1.0) return vec3(v, t, p);
    if (h6 < 2.0) return vec3(q, v, p);
    if (h6 < 3.0) return vec3(p, v, t);
    if (h6 < 4.0) return vec3(p, q, v);
    if (h6 < 5.0) return vec3(t, p, v);
    return vec3(v, p, q);
}

// (1 + tanh(k)) / 2, k held within +-10.
float Rise(float k) {
    float e = exp(2.0 * clamp(k, -10.0, 10.0));
    return 0.5 + 0.5 * (e - 1.0) / (e + 1.0);
}

// A clock's light between 600 and 1800 on it: from Rise(a (clock - 600)) to Rise(b (1800 -
// clock)).
float LightWindow(float clock, float a, float b) {
    return Rise(a * (clock - 600.0)) * Rise(b * (1800.0 - clock));
}

// A clock's two glows, as 0.2 and 0.19 of the light: a broad one low in the middle, widest
// when the clock is at 1200, and a small one that goes round an ellipse as the clock does.
float Glow(float clock, vec2 uv) {
    float a = (clock - 600.0) * 3.14159265 / 1200.0;
    float dx = uv.x - 0.5 - 0.4 * cos(a);
    float broad = 4.0 * (uv.y - 0.05) * (uv.y - 0.05) + dx * dx / (1.0 + exp(-0.008 * (clock - 1200.0) * (clock - 1200.0)));
    float ex = uv.x - 0.5 + 0.8 * cos(a);
    float ey = uv.y - 0.99 * sin(a);
    return 0.2 * exp(-4.0 * broad) + 0.19 * exp(-8.0 * (1.25 * ey * ey + ex * ex));
}

void main() {
    // From the bottom of the screen, where the files' first rows go.
    vec2 uv = vec2(screen_uv.x, 1.0 - screen_uv.y);
    vec2 st = SmoothCoord(uv);

    // The day's two months through hue, saturation and value: the value lit by the day's
    // window, fading up the screen outside it, and by the glows; the saturation pushed up
    // where the light is low, less in mid-month, and down in the glows.
    float dayGlow = Glow(clocks.x, uv);
    float mid = exp(-0.01 * (clocks.z - 15.0) * (clocks.z - 15.0));
    float value = LightWindow(clocks.x, 0.005, 0.01) * exp(-6.4 * uv.y * (1.0 - LightWindow(clocks.x, 0.005, 0.005)))
        * (dayGlow + 0.6);
    float saturation = (2.0 - exp(-6.4 * uv.y * (1.0 - LightWindow(clocks.x, 0.01, 0.01))) - 0.25 * mid) * (0.9 - dayGlow);
    vec3 hsv1 = RgbToHsv(texture(day1_map, st).rgb);
    vec3 hsv2 = RgbToHsv(texture(day2_map, st).rgb);
    vec3 day1 = clamp(HsvToRgb(vec3(hsv1.x, hsv1.y * saturation, hsv1.z * value)), 0.0, 1.0);
    vec3 day2 = clamp(HsvToRgb(vec3(hsv2.x, hsv2.y * saturation, hsv2.z * value)), 0.0, 1.0);

    // Next month comes in from the bottom of the screen up, its edge soft in mid-month and
    // sharp at the ends.
    float m = clocks.z;
    float edge = clamp((uv.y + 1.0 - 0.1 * m) * (0.1 + (0.4 / 9.0) * (m - 15.0) * (m - 15.0)), -10.0, 10.0);
    float next = 1.0 - Rise(edge);
    vec3 day = mix(day1, day2, next);

    // The night's textures, under the night's own light, which never goes below NIGHT WHIT
    // BIAS.
    float level = LightWindow(clocks.y, 0.005, 0.01) * exp(-6.4 * uv.y * (1.0 - LightWindow(clocks.y, 0.005, 0.005)))
        * (Glow(clocks.y, uv) + 0.6);
    level = clamp(max(level, clocks.w), 0.0, 1.0);
    vec3 night = level * mix(texture(night1_map, st).rgb, texture(night2_map, st).rgb, next);

    colour = vec4(mix(night, day, mixes.x), mixes.z);
}
