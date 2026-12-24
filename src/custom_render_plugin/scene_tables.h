#pragma once
// Ported from Nagare (MIT, see NAGARE-LICENSE.txt), which traced it in 4.93.

#include "custom_render_plugin/scene.h"
#include "gfx/image.h"

#include <array>
#include <cstdint>

// The numbers the scene's shaders need, worked out as the firmware does.
namespace custom_render {

// 0x52AD8.
struct BackdropClocks {
    float day_time, night_time;
    float night_day_blend;  // 0 night, 1 day
    float night_brightness;
    float month_time;  // 0 to 30 through the month
    int this_month, next_month;  // from 0
};
BackdropClocks ClocksAt(const SceneSettings& settings, const Moment& moment);

// The six blur levels and their share of the glare. 0x71384 and 0x7B188.
struct GlareWeights {
    static constexpr int kLevels = 6;
    static constexpr int kTaps = 8;  // from the centre outwards
    std::array<std::array<float, 4>, kTaps> blur{};  // red, green, blue
    std::array<float, kLevels> levels{};
};
GlareWeights GlareAt(const SceneSettings& settings);

// 32 x 32 bytes of dither, new every frame. 0x71794.
using Noise = std::array<std::uint8_t, 32 * 32>;
void FillNoise(Noise& noise, std::uint32_t& counter, float dither);

gfx::Image StripesTexture();  // 0x4BAD0, 16 x 4
// 0x4B928: 4096 steps of light split into a fine part (red) and a coarse one
// (green), laid out in rows of 64.
gfx::Image EncodeTexture();

}  // namespace custom_render
