#pragma once

#include <array>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>

namespace custom_render {

// The values in an ICONS.mnu file, in the order the firmware defines them
// (0x46548). Angles are in degrees.
enum class Setting {
    AttnDiff, AttnEnv, AttnSpec1, AttnSpec2, Spec1Pow, Spec2Pow,
    AmbR, AmbG, AmbB,
    Lit1AngZ, Lit1AngX, Lit2AngZ, Lit2AngX,
    RefrR, RefrG, RefrB, RefrScl, RefrBlur, RefrTweak,
    TimeColorMix, Glass, ParBias, ParScl,
    ShadowStren, ShadowX, ShadowY,
    Expose, MultiSamp, MultiRot, SsMethod, MipBias,
    Count,
};

class IconSettings {
public:
    // Changes the values a "#MNU_1.0" file names and keeps the others.
    std::expected<void, std::string> Apply(std::span<const std::uint8_t> file);
    static IconSettings Blend(const IconSettings& from, const IconSettings& to, float t);

    float operator[](Setting setting) const { return values_[static_cast<std::size_t>(setting)]; }

private:
    std::array<float, static_cast<std::size_t>(Setting::Count)> values_{};
};

// Which two sets apply at a time of day, and how far between them. Table 0x9C98C.
struct DayPhase {
    std::string_view from, to;  // folders in icons.qrc
    float blend;
};
DayPhase PhaseAt(float day_fraction);

// How far a date is into the year.
struct MonthPosition {
    int month;       // from 0
    float fraction;  // of that month
};
MonthPosition MonthAt(int month, int day);  // both from 1

// Position in widgets/other/amb.bmp, whose columns are hours and rows months.
struct TimeColour {
    float u, v;
};
TimeColour TimeColourAt(float day_fraction, int month, int day);  // month and day from 1

}  // namespace custom_render
