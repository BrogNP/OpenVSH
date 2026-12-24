#include "custom_render_plugin/scene_settings.h"

#include "custom_render_plugin/mnu.h"
#include "custom_render_plugin/smooth.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>
#include <optional>

namespace custom_render {
namespace {

constexpr float kNone = std::numeric_limits<float>::quiet_NaN();

struct Entry {
    std::string_view file, name;
    // The default in the code, for values the base file leaves out (from 0x23844).
    float fallback = kNone;
};

constexpr std::string_view kLine = "LINE1.mnu", kHdr = "HDR.mnu", kBack = "BACKGROUND.mnu",
                           kPart = "PARTICLES.mnu", kUi = "PARTICLES_UI.mnu",
                           kSpe = "PARTICLES_SPE.mnu";
constexpr std::string_view kFiles[] = {kLine, kHdr, kBack, kPart, kUi, kSpe};

// In the order of Param.
constexpr Entry kEntries[] = {
    {kLine, "DAMPING"}, {kLine, "LENGTH"}, {kLine, "TENSION"}, {kLine, "SPACING"},
    {kLine, "THINNESS"}, {kLine, "BRIGHTNESS"}, {kLine, "MIPMAP BIAS"}, {kLine, "FRESNEL"},
    {kLine, "TIMESTEP"}, {kLine, "PERTURBATION"}, {kLine, "POS X"}, {kLine, "POS Y"},
    {kLine, "POS Z"}, {kLine, "ANG X"}, {kLine, "ANG Y"}, {kLine, "ANG Z"}, {kLine, "ANG ROT"},
    {kLine, "END Y"}, {kLine, "END Z"}, {kLine, "FFD SCALE1 X"}, {kLine, "FFD SCALE1 Y"},
    {kLine, "FFD SCALE1 Z"}, {kLine, "FFD SCALE2 X"}, {kLine, "FFD SCALE2 Y"},
    {kLine, "FFD SCALE2 Z"}, {kLine, "FFD OFFSET X"}, {kLine, "FFD OFFSET Y"},
    {kLine, "FFD OFFSET Z"}, {kLine, "FFD PARAM 1"},

    {kHdr, "EXPOSURE"}, {kHdr, "WHITE LEVEL"}, {kHdr, "GLARE LEVEL"}, {kHdr, "GLARE THRESH"},
    {kHdr, "GAUSSIAN RAD R"}, {kHdr, "GAUSSIAN RAD G"}, {kHdr, "GAUSSIAN RAD B"},
    {kHdr, "GLARE SUM POW"}, {kHdr, "DITHER", 1.0f / 255.0f},

    {kBack, "1 RED"}, {kBack, "1 GREEN"}, {kBack, "1 BLUE"},
    {kBack, "2 RED"}, {kBack, "2 GREEN"}, {kBack, "2 BLUE"},
    {kBack, "3 RED"}, {kBack, "3 GREEN"}, {kBack, "3 BLUE"},
    {kBack, "4 RED"}, {kBack, "4 GREEN"}, {kBack, "4 BLUE"}, {kBack, "COLOUR SHADER"},
    {kBack, "NIGHT BLEND", 1.0f}, {kBack, "NIGHT2DAY BEGIN", 4.0f},
    {kBack, "NIGHT2DAY END", 6.0f}, {kBack, "DAY2NIGHT BEGIN", 18.0f},
    {kBack, "DAY2NIGHT END", 20.0f}, {kBack, "DAYSPREAD", 0.0f},
    {kBack, "NIGHT WHIT BIAS", 0.5f},

    {kPart, "emit vel min"}, {kPart, "emit vel mul"}, {kPart, "emit vel var"},
    {kPart, "emit cone angle"}, {kPart, "emit neg prob"}, {kPart, "emit vel zscale"},
    {kPart, "emit per frame"}, {kPart, "emit prob"}, {kPart, "aging speed"},
    {kPart, "aging variance"}, {kPart, "friction"}, {kPart, "spin time scale"},
    {kPart, "delta time"}, {kPart, "gravity"}, {kPart, "wind dir x"}, {kPart, "wind dir y"},
    {kPart, "wind dir z"}, {kPart, "wind scale"}, {kPart, "wind scale 10"},
    {kPart, "brownian scale"}, {kPart, "spot pos x"}, {kPart, "spot pos y"},
    {kPart, "spot pos z"}, {kPart, "spot attn x"}, {kPart, "spot attn y"},
    {kPart, "spot attn z"}, {kPart, "specular power"}, {kPart, "specular coeff"},
    {kPart, "lambert coeff"}, {kPart, "exposure"}, {kPart, "fresnel"}, {kPart, "color_control"},
    {kPart, "iridescent exp"}, {kPart, "global alpha"}, {kPart, "size middle"},
    {kPart, "size near"}, {kPart, "size far"}, {kPart, "near focus"},
    {kPart, "near focus_dist"}, {kPart, "near focus_pow"}, {kPart, "near darkness"},
    {kPart, "near fuzziness"}, {kPart, "far focus"}, {kPart, "far focus_dist"},
    {kPart, "far focus_pow"}, {kPart, "far darkness"}, {kPart, "near align"},
    {kPart, "size align"}, {kPart, "glare"}, {kPart, "glare scale"}, {kPart, "glare p1"},
    {kPart, "glare p2"},

    {kUi, "brownian"}, {kUi, "dpad rot max"}, {kUi, "dpad scale x"}, {kUi, "dpad scale y"},
    {kUi, "icon wind"}, {kUi, "icon wind scl x"}, {kUi, "icon wind scl y"},

    {kSpe, "delta time"}, {kSpe, "glare"}, {kSpe, "specular power"}, {kSpe, "size middle"},
    {kSpe, "global alpha"},
};
static_assert(std::size(kEntries) == static_cast<std::size_t>(Param::Count));

// Changes what a file names. Names the scene does not use are skipped, as the
// firmware skips those it never registered.
std::expected<void, std::string> ApplyFile(SceneSettings& settings, std::string_view file,
                                           const std::vector<std::uint8_t>& data) {
    const auto values = ParseMnu(data);
    if (!values) return std::unexpected(std::format("{}: {}", file, values.error()));
    for (const MnuValue& value : *values) {
        for (std::size_t i = 0; i < std::size(kEntries); ++i) {
            if (kEntries[i].file == file && kEntries[i].name == value.name) {
                settings[static_cast<Param>(i)] = value.value;
            }
        }
    }
    return {};
}

std::expected<void, std::string> ApplyFolder(SceneSettings& settings, const cxml::Qrc& lines,
                                             const std::string& folder) {
    for (const std::string_view file : kFiles) {
        if (const auto* const data = lines.Find(folder + std::string(file))) {
            if (const auto ok = ApplyFile(settings, file, *data); !ok) return ok;
        }
    }
    return {};
}

}  // namespace

SceneSettings SceneSettings::Mix(const SceneSettings& from, const SceneSettings& to, float t) {
    SceneSettings result;
    for (std::size_t i = 0; i < result.values_.size(); ++i) {
        result.values_[i] = from.values_[i] + (to.values_[i] - from.values_[i]) * t;
    }
    // A whole number takes its new value at once (0x1DE90).
    result[Param::ColourShader] = to[Param::ColourShader];
    // The only value whose default lies outside its range (0x1DD78).
    result[Param::DaySpread] = std::clamp(result[Param::DaySpread], 1.0f, 3.0f);
    return result;
}

std::expected<SceneSettings::Sets, std::string> SceneSettings::LoadSets(const cxml::Qrc& lines) {
    SceneSettings base;
    for (std::size_t i = 0; i < std::size(kEntries); ++i) base.values_[i] = kEntries[i].fallback;
    if (const auto ok = ApplyFolder(base, lines, ""); !ok) return std::unexpected(ok.error());
    for (std::size_t i = 0; i < std::size(kEntries); ++i) {
        if (std::isnan(base.values_[i])) {
            return std::unexpected(std::format("{} has no \"{}\"", kEntries[i].file,
                                               kEntries[i].name));
        }
    }
    Sets sets;
    // The sets something in 4.93 applies, and those of the cold boot.
    for (const char* const name : {"black", "coldboot1", "coldboot2", "night", "yoake", "day",
                                   "higure", "music_1", "gameboot2", "gameboot3", "gameboot4"}) {
        SceneSettings set = base;
        const std::string folder = std::string("override/") + name;
        if (const auto ok = ApplyFolder(set, lines, folder + "/"); !ok) {
            return std::unexpected(std::format("{}: {}", folder, ok.error()));
        }
        sets.emplace(folder, Mix(set, set, 0.0f));
    }
    return sets;
}

void SettingsBlend::Put(const SceneSettings& set) {
    from_ = current_ = target_ = set;
    time_ = length_ = 0.0f;
    approaching_ = false;
}

void SettingsBlend::Begin(const SceneSettings& target) {
    from_ = current_;
    target_ = target;
    time_ = 0.0f;
}

void SettingsBlend::Ease(const SceneSettings& target, float seconds) {
    Begin(target);
    length_ = seconds;
    approaching_ = false;
}

void SettingsBlend::Approach(const SceneSettings& target) {
    Begin(target);
    approaching_ = true;
}

void SettingsBlend::Advance(float seconds) {
    if (approaching_) {
        // The firmware takes one step per frame, at 60 frames a second.
        current_ = SceneSettings::Mix(current_, target_, 1.0f - std::pow(0.99f, seconds * 60.0f));
        return;
    }
    time_ = std::min(time_ + seconds, length_);
    current_ = SceneSettings::Mix(from_, target_, Smoothstep(0.0f, length_, time_));
}

}  // namespace custom_render
