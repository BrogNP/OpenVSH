// Ported from Nagare (MIT, see NAGARE-LICENSE.txt).
#include "custom_render_plugin/scene_tables.h"

#include "custom_render_plugin/icon_settings.h"
#include "custom_render_plugin/smooth.h"
#include "custom_render_plugin/wave.h"

#include <algorithm>
#include <cmath>

namespace custom_render {

BackdropClocks ClocksAt(const SceneSettings& s, const Moment& moment) {
    const float t = moment.day_fraction;
    // 0x52A28: a curve from 0 to 1 whose slope at both ends is DAYSPREAD.
    const float curve = 3.0f * t * t - 2.0f * t * t * t +
                        s[Param::DaySpread] * (t - 3.0f * t * t + 2.0f * t * t * t);
    const float hours = t * 24.0f;
    const float up = Smoothstep(s[Param::Night2DayBegin], s[Param::Night2DayEnd], hours);
    const float down = Smoothstep(s[Param::Day2NightBegin], s[Param::Day2NightEnd], hours);
    const MonthPosition month = MonthAt(moment.month, moment.day);
    const bool music = s[Param::ColourShader] == 1.0f;
    return {.day_time = music ? t * 1000.0f / 24.0f : 2400.0f * curve,
            .night_time = 2400.0f * std::fmod(t + 0.5f, 1.0f),
            .night_day_blend = 1.0f - s[Param::NightBlend] * (1.0f - up * (1.0f - down)),
            .night_brightness = s[Param::NightWhitBias],
            .month_time = month.fraction * 30.0f,
            .this_month = month.month,
            .next_month = (month.month + 1) % 12};
}

GlareWeights GlareAt(const SceneSettings& s) {
    GlareWeights weights;
    const std::array<float, 3> radii{s[Param::GaussianRadR], s[Param::GaussianRadG],
                                     s[Param::GaussianRadB]};
    for (std::size_t channel = 0; channel < radii.size(); ++channel) {
        const float sigma = radii[channel];
        const int reach =
            std::clamp(static_cast<int>(std::floor(3.0f * sigma - 1.0f)), 0,
                       GlareWeights::kTaps - 1);
        float total = 0.0f;
        for (int k = 0; k <= reach; ++k) {
            const float weight =
                k == 0 ? 1.0f : std::exp(-static_cast<float>(k * k) / (2.0f * sigma * sigma));
            weights.blur[k][channel] = weight;
            total += k == 0 ? weight : 2.0f * weight;
        }
        for (auto& tap : weights.blur) tap[channel] /= total;
    }
    const float falloff = s[Param::GlareSumPow];
    float sum = 0.0f, power = 1.0f;
    for (float& level : weights.levels) {
        level = power;
        sum += power;
        power *= falloff;
    }
    // GLARE LEVEL counts twice: 0x7B188 and again in 0x7C544.
    const float scale = s[Param::GlareLevel] * s[Param::GlareLevel] / sum;
    for (float& level : weights.levels) level *= scale;
    return weights;
}

void FillNoise(Noise& noise, std::uint32_t& counter, float dither) {
    for (std::uint8_t& texel : noise) {
        const float u = HashNoise(static_cast<std::int32_t>(++counter)) * 0.5f + 0.5f;
        texel = static_cast<std::uint8_t>(std::clamp(u * dither * 8.0f, 0.0f, 1.0f) * 255.0f);
    }
}

gfx::Image StripesTexture() {
    gfx::Image image{16, 4, 1, {}};
    for (int row = 0; row < 4; ++row) {
        const float r = static_cast<float>(row) / 3.0f;
        const float power = r * 20.0f * r * r;
        const float scale = r * 0.5f + 0.5f;
        for (int column = 0; column < 16; ++column) {
            const float x = static_cast<float>(column) / 15.0f - 0.5f;
            const float base = -4.0f * x * x + 1.01f;
            const auto shaped =
                static_cast<float>(std::pow(static_cast<double>(base), power) * scale);
            const auto value = static_cast<std::uint8_t>(std::min(shaped, 1.0f) * 255.0f);
            image.pixels.insert(image.pixels.end(), 4, value);
        }
    }
    return image;
}

gfx::Image EncodeTexture() {
    gfx::Image image{64, 64, 1, {}};
    for (int n = 0; n < 4096; ++n) {
        const float v = static_cast<float>(n) / 4095.0f * 32.0f * 4.0f;
        const float whole = std::floor(v);
        const auto fine = static_cast<std::uint8_t>((v - whole) * 0.25f * 255.0f);
        const auto coarse =
            static_cast<std::uint8_t>(std::min(whole * 0.015625f * 255.0f, 255.0f));
        image.pixels.insert(image.pixels.end(), {std::uint8_t{0}, coarse, fine, std::uint8_t{0}});
    }
    return image;
}

}  // namespace custom_render
