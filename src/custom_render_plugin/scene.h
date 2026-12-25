#pragma once

#include "custom_render_plugin/scene_settings.h"

#include <ctime>
#include <string_view>

namespace custom_render {

// A value on its way to another along the easing curve.
class Animation {
public:
    explicit Animation(float value) : value_(value), from_(value), to_(value) {}
    void Start(float to, float seconds);
    void Advance(float seconds);
    float value() const { return value_; }

private:
    float value_, from_, to_;
    float time_ = 0.0f;
    float length_ = 0.0f;
};

// The moment the backdrop shows, and how long it takes to come in.
struct Moment {
    float day_fraction = 0.0f;
    int month = 1, day = 1;
    float seconds = 0.0f;
    unsigned serial = 0;  // changes with each one handed over
};

// What drives the background: which settings apply at which time, the clock and
// the fade. Knows nothing of drawing. The struct at 0xA03A8.
class Scene {
public:
    // `sets` must hold every set LoadSets returns.
    Scene(SceneSettings::Sets sets, const std::tm& now);  // 0x11D68 and 0x12138

    void Advance(float seconds, const std::tm& now);

    // Event 1, sub-event 0: the start of the XMB (BootBG2, 0x110DC).
    void StartColdBoot(const std::tm& now);
    void EndColdBoot(const std::tm& now);  // NormalBG2, 0x11B20
    void FollowClockAgain() { cold_boot_ = false; }  // ShowGUI, 0x4110
    // Event 0, sub-event 6: the user's colour, 0 for the clock's or a month from 1 to
    // 12. While the start still plays, it shows at the first tick after. 0x15B54.
    void SetColour(int colour, const std::tm& now);
    // Event 0, sub-events 2, 3 and 7 all end up here. 0x1AFDC.
    void Fade(float brightness, float seconds) { fade_.Start(brightness, seconds); }

    const SceneSettings& settings() const { return blend_.current(); }
    const Moment& moment() const { return moment_; }
    // The time of day that the settings are for.
    float cycle_day_fraction() const { return cycle_day_fraction_; }
    float fade() const { return fade_.value(); }
    // Goes up when the wave and the particles must start again.
    unsigned restarts() const { return restarts_; }

private:
    const SceneSettings& Set(std::string_view name) const;
    void FollowClock(const std::tm& now, float seconds);          // 0x11C58
    void ApplyCycle(const std::tm& now, float seconds);           // 0x11600
    void ShowMoment(float day_fraction, const std::tm& date, float seconds);  // 0x10900

    SceneSettings::Sets sets_;
    SettingsBlend blend_;
    Moment moment_;
    float cycle_day_fraction_ = 0.0f;
    int colour_ = 0;  // 0xA03B8
    Animation fade_{0.0f};  // black until something asks for light (0x4FB54)
    bool cold_boot_ = false;  // the clock is ignored meanwhile
    float until_tick_ = 1.0f;
    float hold_ = 5.0f;  // ticks do nothing for this long after start-up
    unsigned restarts_ = 0;
};

}  // namespace custom_render
