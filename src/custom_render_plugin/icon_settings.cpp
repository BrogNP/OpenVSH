#include "custom_render_plugin/icon_settings.h"

#include "custom_render_plugin/mnu.h"

#include <algorithm>
#include <format>

namespace custom_render {
namespace {

constexpr std::array<std::string_view, static_cast<std::size_t>(Setting::Count)> kNames{
    "ATTN DIFF", "ATTN ENV", "ATTN SPEC1", "ATTN SPEC2", "SPEC1 POW", "SPEC2 POW",
    "AMB R", "AMB G", "AMB B",
    "LIT1 ANG Z", "LIT1 ANG X", "LIT2 ANG Z", "LIT2 ANG X",
    "REFR R", "REFR G", "REFR B", "REFR SCL", "REFR BLUR", "REFR TWEAK",
    "TIME COLOR MIX", "GLASS", "PAR BIAS", "PAR SCL",
    "SHADOW STREN", "SHADOW X", "SHADOW Y",
    "EXPOSE", "MULTI SAMP", "MULTI ROT", "SS METHOD", "MIP BIAS"};

struct Key {
    float time;
    std::string_view set;
};

// Night, dawn, day, dusk, night.
constexpr Key kDay[] = {
    {0.0f, "override/night"},       {0.0416670f, "override/night"},
    {0.2083330f, "override/yoake"}, {0.2916670f, "override/yoake"},
    {0.4583330f, "override/day"},   {0.5416670f, "override/day"},
    {0.7083330f, "override/higure"}, {0.7916670f, "override/higure"},
    {0.9583330f, "override/night"}, {1.0f, "override/night"},
};

}  // namespace

std::expected<void, std::string> IconSettings::Apply(std::span<const std::uint8_t> file) {
    const auto values = ParseMnu(file);
    if (!values) return std::unexpected(values.error());
    for (const MnuValue& value : *values) {
        const auto name = std::ranges::find(kNames, value.name);
        if (name == kNames.end()) {
            return std::unexpected(std::format("unknown name \"{}\"", value.name));
        }
        values_[static_cast<std::size_t>(name - kNames.begin())] = value.value;
    }
    return {};
}

IconSettings IconSettings::Blend(const IconSettings& from, const IconSettings& to, float t) {
    IconSettings result;
    for (std::size_t i = 0; i < result.values_.size(); ++i) {
        result.values_[i] = from.values_[i] + (to.values_[i] - from.values_[i]) * t;
    }
    return result;
}

// 0x11600.
DayPhase PhaseAt(float day_fraction) {
    for (std::size_t i = 1; i < std::size(kDay); ++i) {
        const Key& from = kDay[i - 1];
        const Key& to = kDay[i];
        if (day_fraction < to.time) {
            return {from.set, to.set, (day_fraction - from.time) / (to.time - from.time)};
        }
    }
    return {kDay[0].set, kDay[0].set, 0.0f};
}

// 0x10900.
MonthPosition MonthAt(int month, int day) {
    constexpr int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const int index = std::clamp(month, 1, 12) - 1;
    // 29 February counts as the 28th.
    const int days = kDays[index];
    return {index, static_cast<float>(std::min(day, days) - 1) / static_cast<float>(days)};
}

// 0x449B4.
TimeColour TimeColourAt(float day_fraction, int month, int day) {
    const MonthPosition at = MonthAt(month, day);
    return {day_fraction, (static_cast<float>(at.month) + at.fraction) / 12.0f + 1.0f / 24.0f};
}

}  // namespace custom_render
