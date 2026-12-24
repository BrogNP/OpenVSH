#include "custom_render_plugin/icon_settings.h"

#include <algorithm>
#include <charconv>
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
    std::string_view text(reinterpret_cast<const char*>(file.data()), file.size());
    if (!text.starts_with("#MNU_1.0")) return std::unexpected("not a settings file");
    while (!text.empty()) {
        const std::size_t end = std::min(text.find('\n'), text.size());
        std::string_view line = text.substr(0, end);
        text.remove_prefix(std::min(end + 1, text.size()));
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.remove_suffix(1);
        if (line.empty() || line.front() == '#') continue;
        // NAME:type:value
        const std::size_t type = line.find(':');
        const std::size_t value = type == line.npos ? line.npos : line.find(':', type + 1);
        if (value == line.npos) return std::unexpected(std::format("bad line \"{}\"", line));
        const auto name = std::ranges::find(kNames, line.substr(0, type));
        float number = 0.0f;
        const char* const last = line.data() + line.size();
        const auto [stop, error] = std::from_chars(line.data() + value + 1, last, number);
        if (name == kNames.end() || error != std::errc{} || stop != last) {
            return std::unexpected(std::format("bad line \"{}\"", line));
        }
        values_[static_cast<std::size_t>(name - kNames.begin())] = number;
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

// 0x10900 and 0x449B4.
TimeColour TimeColourAt(float day_fraction, int month, int day) {
    constexpr int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    float months = static_cast<float>(month - 1);
    if (month >= 1 && month <= 12) {
        // 29 February counts as the 28th.
        const int days = kDays[month - 1];
        months += static_cast<float>(std::min(day, days) - 1) / static_cast<float>(days);
    }
    return {day_fraction, months / 12.0f + 1.0f / 24.0f};
}

}  // namespace custom_render
