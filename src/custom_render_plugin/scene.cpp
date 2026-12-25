#include "custom_render_plugin/scene.h"

#include "custom_render_plugin/icon_settings.h"
#include "custom_render_plugin/smooth.h"

#include <algorithm>
#include <utility>

namespace custom_render {
namespace {

float DayFraction(const std::tm& now) {
    return static_cast<float>(now.tm_hour * 3600 + now.tm_min * 60 + std::min(now.tm_sec, 59)) /
           86400.0f;
}

}  // namespace

void Animation::Start(float to, float seconds) {
    from_ = value_;
    to_ = to;
    time_ = 0.0f;
    length_ = seconds;
}

void Animation::Advance(float seconds) {
    time_ = std::min(time_ + seconds, length_);
    value_ = from_ + (to_ - from_) * Smoothstep(0.0f, length_, time_);
}

Scene::Scene(SceneSettings::Sets sets, const std::tm& now) : sets_(std::move(sets)) {
    blend_.Put(Set("override/black"));
    FollowClock(now, 5.0f);
}

const SceneSettings& Scene::Set(std::string_view name) const { return sets_.find(name)->second; }

void Scene::ApplyCycle(const std::tm& now, float seconds) {
    cycle_day_fraction_ = DayFraction(now);
    const DayPhase phase = PhaseAt(cycle_day_fraction_);
    blend_.Ease(SceneSettings::Mix(Set(phase.from), Set(phase.to),
                                   Smoothstep(0.0f, 1.0f, phase.blend)),
                seconds);
}

void Scene::ShowMoment(float day_fraction, const std::tm& date, float seconds) {
    moment_ = {day_fraction, date.tm_mon + 1, date.tm_mday, seconds, moment_.serial + 1};
}

void Scene::FollowClock(const std::tm& now, float seconds) {
    std::tm shown = now;
    if (colour_ != 0) {
        // Noon on the first of that month.
        shown.tm_mon = colour_ - 1;
        shown.tm_mday = 1;
        shown.tm_hour = 12;
        shown.tm_min = shown.tm_sec = 0;
    }
    ApplyCycle(shown, seconds);
    ShowMoment(DayFraction(shown), shown, seconds);
}

void Scene::SetColour(int colour, const std::tm& now) {
    colour_ = colour >= 0 && colour <= 12 ? colour : 0;
    if (hold_ <= 0.0f && !cold_boot_) FollowClock(now, 1.0f);
}

void Scene::StartColdBoot(const std::tm& now) {
    ++restarts_;
    cold_boot_ = true;
    blend_.Put(Set("override/coldboot1"));
    blend_.Approach(Set("override/coldboot2"));
    ShowMoment(10.0f / 24.0f, now, 7.5f);
}

void Scene::EndColdBoot(const std::tm& now) { ApplyCycle(now, 7.5f); }

void Scene::Advance(float seconds, const std::tm& now) {
    hold_ -= seconds;
    until_tick_ -= seconds;
    if (until_tick_ <= 0.0f) {
        until_tick_ = std::max(until_tick_ + 1.0f, 0.0f);
        if (hold_ <= 0.0f && !cold_boot_) FollowClock(now, 1.0f);
    }
    blend_.Advance(seconds);
    fade_.Advance(seconds);
}

}  // namespace custom_render
