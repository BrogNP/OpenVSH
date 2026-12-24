#include "paf/timer.h"

#include <algorithm>
#include <cmath>

namespace paf {
namespace {

// Fraction of the remaining distance covered per frame, by duration in frames.
// Constants from 0x68EB04 (curve 5) and 0x68EB1C (curve 4).
float DampingFor(Curve curve, int frames) {
    if (curve == Curve::Damp) {
        constexpr std::array table{1.0f, 0.96153849f, 0.78125f, 0.63694263f, 0.52910054f};
        if (frames <= 4) return table[static_cast<std::size_t>(std::max(frames, 0))];
        return 1.0f / std::fma(static_cast<float>(frames - 5), 0.33333299f, 2.2f);
    }
    if (curve == Curve::DampSlow) {
        constexpr std::array table{1.0f,        0.99502486f, 0.90497738f, 0.79051381f, 0.68728518f,
                                   0.60422963f, 0.53763443f, 0.48426148f, 0.43956041f, 0.40160641f,
                                   0.37037036f, 0.34305319f, 0.31948879f, 0.29895365f, 0.28089887f};
        if (frames <= 14) return table[static_cast<std::size_t>(std::max(frames, 0))];
        return 1.0f / std::fma(static_cast<float>(frames - 15), 0.21699999f, 3.7750001f);
    }
    return 0.0f;
}

}  // namespace

namespace {
const FrameClock* g_clock = nullptr;
}

const FrameClock& FrameClock::Current() {
    static const FrameClock nominal;
    return g_clock ? *g_clock : nominal;
}

void FrameClock::SetCurrent(const FrameClock* clock) { g_clock = clock; }

FrameClock::FrameClock(float frame_ms) : interval_(frame_ms * 0.001f), rate_(1.0f / interval_) {
    deltas_.fill(interval_);
}

void FrameClock::Update(std::chrono::microseconds delta) {
    std::shift_right(deltas_.begin(), deltas_.end(), 1);
    deltas_.front() = std::min(static_cast<float>(delta.count()) * 1e-6f, 0.1f);

    float sum = 0.0f;
    for (const float d : deltas_) sum += d;
    const float frames = sum * rate_ * 0.16666667f;

    const float whole = std::trunc(frames);
    float part = frames - whole;
    if (part < 0.1f && whole > 0.9f) {
        part = 0.0f;
    } else if (part > 0.9f) {
        part = 1.0f;
    }
    frames_ = whole + part;
}

PhTimer::PhTimer(const FrameClock& clock, float duration_ms, float delay_ms, Curve curve,
                 Repeat repeat)
    : delay_(delay_ms * 0.001f), curve_(curve), repeat_(repeat) {
    if (delay_ < clock.interval()) state_ = State::Running;

    // Truncated, so 200 ms at 60 Hz is 11 frames rather than 12.
    const int frames = static_cast<int>(duration_ms * 0.001f * clock.rate());
    duration_ = std::max(static_cast<float>(frames) * clock.interval() * 0.999999f,
                         clock.interval());
    inverse_duration_ = 1.0f / duration_;
    // The firmware compares the whole flags word with 4 and 5 here, so a
    // repeating damped timer never gets a damping factor. Nothing traced so
    // far starts one.
    if (repeat_ == Repeat::None) damping_ = DampingFor(curve_, frames);
}

float PhTimer::DampOnce(float progress) const {
    const float next = std::fma(1.0f - progress, damping_, progress);
    // The small overshoot is what lets the curve reach 1 and finish.
    if (repeat_ != Repeat::None) return next;
    if (curve_ == Curve::DampSlow) return next * 1.0001f;
    if (curve_ == Curve::Damp) return next * 1.00000095f;
    return next;
}

float PhTimer::DoFunc(float t, float frames) const {
    if (curve_ == Curve::DampSlow || curve_ == Curve::Damp) {
        float p = progress_;
        int whole = static_cast<int>(frames);
        const float part = frames - static_cast<float>(whole);
        for (; whole > 0; --whole) p = DampOnce(p);
        if (part > 0.05f) p = std::fma(DampOnce(p) - p, part, p);
        return p;
    }
    if (t >= 1.0f) return 1.0f;
    if (t <= 0.0f) return 0.0f;
    switch (curve_) {
        case Curve::SquareRoot: return std::sqrt(t);
        case Curve::Square: return t * t;
        case Curve::Sine: return (std::sin((t - 0.5f) * 3.1415927f) + 1.0f) * 0.5f;
        default: return t;
    }
}

float PhTimer::Step(const FrameClock& clock, float speed) {
    if (state_ == State::Done && repeat_ != Repeat::None) {
        elapsed_ = repeat_ == Repeat::PingPongReverse ? duration_ : 0.0f;
        state_ = State::Running;
    }

    const float frames = clock.elapsed_frames();
    const float advance = speed * frames * clock.interval();
    const bool reverse = repeat_ == Repeat::PingPongReverse;
    elapsed_ += reverse ? -advance : advance;

    switch (state_) {
        case State::Delay:
            if (delay_ <= elapsed_) {
                state_ = State::Running;
                elapsed_ = 0.0f;
            }
            break;
        case State::Running:
            progress_ = DoFunc(elapsed_ * inverse_duration_, frames);
            if (reverse && progress_ <= 0.0f) {
                progress_ = 0.0f;
                state_ = State::Done;
                repeat_ = Repeat::PingPong;
            } else if (!reverse && progress_ >= 1.0f) {
                progress_ = 1.0f;
                state_ = State::Done;
                if (repeat_ == Repeat::PingPong) repeat_ = Repeat::PingPongReverse;
            }
            break;
        case State::Done:
            elapsed_ = duration_;
            progress_ = 1.0f;
            break;
    }
    return progress_;
}

}  // namespace paf
