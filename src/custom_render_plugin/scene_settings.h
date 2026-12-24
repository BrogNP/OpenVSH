#pragma once

#include "cxml/qrc.h"

#include <array>
#include <cstdint>
#include <expected>
#include <map>
#include <string>
#include <string_view>

namespace custom_render {

// The values the scene uses from the settings files in lines.qrc, file by file.
enum class Param : std::uint8_t {
    // LINE1.mnu
    Damping, Length, Tension, Spacing, Thinness, Brightness, MipmapBias, Fresnel,
    Timestep, Perturbation, PosX, PosY, PosZ, AngX, AngY, AngZ, AngRot, EndY, EndZ,
    FfdScale1X, FfdScale1Y, FfdScale1Z, FfdScale2X, FfdScale2Y, FfdScale2Z,
    FfdOffsetX, FfdOffsetY, FfdOffsetZ, FfdParam1,
    // HDR.mnu
    Exposure, WhiteLevel, GlareLevel, GlareThresh, GaussianRadR, GaussianRadG, GaussianRadB,
    GlareSumPow, Dither,
    // BACKGROUND.mnu
    Colour1R, Colour1G, Colour1B, Colour2R, Colour2G, Colour2B,
    Colour3R, Colour3G, Colour3B, Colour4R, Colour4G, Colour4B, ColourShader,
    NightBlend, Night2DayBegin, Night2DayEnd, Day2NightBegin, Day2NightEnd, DaySpread,
    NightWhitBias,
    // PARTICLES.mnu
    EmitVelMin, EmitVelMul, EmitVelVar, EmitConeAngle, EmitNegProb, EmitVelZscale,
    EmitPerFrame, EmitProb, AgingSpeed, AgingVariance, Friction, SpinTimeScale, DeltaTime,
    Gravity, WindDirX, WindDirY, WindDirZ, WindScale, WindScale10, BrownianScale,
    SpotPosX, SpotPosY, SpotPosZ, SpotAttnX, SpotAttnY, SpotAttnZ, SpecularPower,
    SpecularCoeff, LambertCoeff, ParticleExposure, ParticleFresnel, ColorControl,
    IridescentExp, GlobalAlpha, SizeMiddle, SizeNear, SizeFar, NearFocus, NearFocusDist,
    NearFocusPow, NearDarkness, NearFuzziness, FarFocus, FarFocusDist, FarFocusPow,
    FarDarkness, NearAlign, SizeAlign, Glare, GlareScale, GlareP1, GlareP2,
    // PARTICLES_UI.mnu
    UiBrownian, DpadRotMax, DpadScaleX, DpadScaleY, IconWind, IconWindSclX, IconWindSclY,
    // PARTICLES_SPE.mnu
    SpeDeltaTime, SpeGlare, SpeSpecularPower, SpeSizeMiddle, SpeGlobalAlpha,
    Count,
};

class SceneSettings {
public:
    float operator[](Param param) const { return values_[static_cast<std::size_t>(param)]; }
    float& operator[](Param param) { return values_[static_cast<std::size_t>(param)]; }

    // Each value a part of the way from one set to another, held to its range.
    static SceneSettings Mix(const SceneSettings& from, const SceneSettings& to, float t);

    // Every set in lines.qrc by folder, such as "override/night": the base files
    // with the folder's own on top.
    using Sets = std::map<std::string, SceneSettings, std::less<>>;
    static std::expected<Sets, std::string> LoadSets(const cxml::Qrc& lines);

private:
    std::array<float, static_cast<std::size_t>(Param::Count)> values_{};
};

// Moves the settings from where they stand to a new set. 0x39728 and qgl_base 0x1E8C8.
class SettingsBlend {
public:
    void Put(const SceneSettings& set);                       // at once
    void Ease(const SceneSettings& target, float seconds);    // along the easing curve
    void Approach(const SceneSettings& target);               // 1% of what is left per frame
    void Advance(float seconds);

    const SceneSettings& current() const { return current_; }

private:
    void Begin(const SceneSettings& target);

    SceneSettings from_, current_, target_;
    float time_ = 0.0f;
    float length_ = 0.0f;
    bool approaching_ = false;
};

}  // namespace custom_render
