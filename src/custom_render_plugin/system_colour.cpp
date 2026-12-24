#include "custom_render_plugin/system_colour.h"

#include "custom_render_plugin/icon_settings.h"

namespace custom_render {
namespace {

constexpr std::array<std::array<float, 3>, 12> kMonths{{  // 0x91AA0
    {0.64f, 0.64f, 0.64f}, {0.74f, 0.68f, 0.37f}, {0.61f, 0.70f, 0.35f}, {0.74f, 0.48f, 0.56f},
    {0.24f, 0.60f, 0.36f}, {0.53f, 0.42f, 0.64f}, {0.33f, 0.68f, 0.72f}, {0.33f, 0.49f, 0.77f},
    {0.64f, 0.39f, 0.78f}, {0.74f, 0.68f, 0.36f}, {0.50f, 0.43f, 0.31f}, {0.70f, 0.29f, 0.28f},
}};
// 0x91B30 holds a colour and its share for each hour. The colour is always this.
constexpr std::array<float, 3> kNight{0.30f, 0.30f, 0.32f};
constexpr std::array<float, 24> kNightShare{
    1.0f, 0.9f, 0.7f, 0.5f, 0.3f, 0.1f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
    0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.1f, 0.3f, 0.5f, 0.7f, 0.9f, 1.0f,
};

float Mix(float a, float b, float t) { return a * (1.0f - t) + b * t; }

}  // namespace

std::array<float, 4> SystemColourAt(const std::tm& now) {
    const MonthPosition month = MonthAt(now.tm_mon + 1, now.tm_mday);
    const float into_hour = static_cast<float>(now.tm_min * 60 + now.tm_sec) / 3600.0f;
    const float night =
        Mix(kNightShare[now.tm_hour], kNightShare[(now.tm_hour + 1) % 24], into_hour);
    std::array<float, 4> colour{0.0f, 0.0f, 0.0f, 1.0f};
    for (std::size_t i = 0; i < 3; ++i) {
        const float day =
            Mix(kMonths[month.month][i], kMonths[(month.month + 1) % 12][i], month.fraction);
        colour[i] = Mix(day, kNight[i], night);
    }
    return colour;
}

}  // namespace custom_render
