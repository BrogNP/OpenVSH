#include "basic_plugins/busy.h"

#include "platform/local_time.h"

#include <array>
#include <cmath>
#include <numbers>

namespace basic_plugins::busy {
namespace {

constexpr int kPriority = 0x14;
constexpr float kFadeMs = 100.0f;     // 0x47F68
constexpr float kTurnMs = 750.0f;     // 0x47F58
constexpr float kUpdateMs = 1000.0f;  // 0x47F70
constexpr int kTimer = 0x1F4;
constexpr float kTurn = 2.0f * std::numbers::pi_v<float>;

paf::PhPlane* Plane(const char* name) {
    const paf::View* const view = paf::View::Find("system_plugin");
    return view ? dynamic_cast<paf::PhPlane*>(view->FindWidget(name)) : nullptr;
}

// 0x3354: `part` is how far round the clock face.
void TurnTo(const char* name, float part) {
    paf::PhPlane* const hand = Plane(name);
    if (!hand) return;
    float target = (part > 0.5f ? 1.0f - part : -part) * kTurn;
    // The firmware reads the angle back from a matrix, so within half a turn of 0.
    const float now = std::remainder(hand->angle.value(), kTurn);
    hand->angle.Set(now);
    if (now < target) target -= kTurn;  // always clockwise
    hand->angle.MoveTo(target, kTurnMs, paf::FrameClock::Current());
}

// 0x3454.
void SetHands() {
    const std::tm time = platform::LocalTime();
    const int in_hour = time.tm_min * 60 + time.tm_sec;
    TurnTo("busy_long", static_cast<float>(in_hour) / 3600.0f);
    TurnTo("busy_short", static_cast<float>(time.tm_hour % 12 * 3600 + in_hour) / 43200.0f);
}

void KeepTime(paf::PhPlane& icon) {
    SetHands();
    icon.SetTimer(kTimer, kUpdateMs, [&icon] { KeepTime(icon); });
}

}  // namespace

void Open(paf::View& view) {
    if (!view.PageOpen("page_busy", kPriority)) return;
    for (const char* const name :
         {"busy_icon_shadow", "busy_icon_anim1", "busy_icon", "busy_short", "busy_long"}) {
        if (paf::PhPlane* const plane = Plane(name)) plane->alpha.Set(0.0f);
    }
    if (paf::PhPlane* const shadow = Plane("busy_icon_shadow")) shadow->SetSubtract(true);
}

// 0x3584.
void ShowClock(bool show) {
    paf::PhPlane* const icon = Plane("busy_icon");
    if (!icon) return;
    const paf::FrameClock& clock = paf::FrameClock::Current();
    for (const char* const name : {"busy_icon", "busy_icon_shadow", "busy_long", "busy_short"}) {
        if (paf::PhPlane* const plane = Plane(name)) {
            plane->alpha.MoveTo(show ? 1.0f : 0.0f, kFadeMs, clock, paf::Curve::Linear);
        }
    }
    if (show) {
        KeepTime(*icon);
    } else {
        icon->ClearTimer(kTimer);
        SetHands();
    }
}

}  // namespace basic_plugins::busy
