#pragma once

#include "paf/export.h"

#include <array>
#include <chrono>

namespace paf {

// Turns real frame times into "elapsed frames", the unit PAF animations use.
// vsh.elf: PafUpdateElapsedFrames 0x372158, SetFrameTime 0x3981A0.
class PAF_API FrameClock {
public:
    explicit FrameClock(float frame_ms = 1000.0f / 60.0f);

    // The shell's clock, for plugins that start animations. Never null once the
    // shell runs.
    static const FrameClock& Current();
    static void SetCurrent(const FrameClock* clock);

    // Averages the last six frame times and snaps near-whole results.
    void Update(std::chrono::microseconds delta);

    float interval() const { return interval_; }  // seconds per nominal frame
    float rate() const { return rate_; }
    float elapsed_frames() const { return frames_; }
    float GetFrameTime() const { return interval_ * frames_; }  // seconds

private:
    float interval_;
    float rate_;
    float frames_ = 1.0f;
    std::array<float, 6> deltas_;
};

enum class Curve : unsigned {
    Linear = 0,
    SquareRoot = 1,
    Square = 2,
    Sine = 3,
    DampSlow = 4,
    Damp = 5,  // used by all XMB navigation
};

enum class Repeat : unsigned {
    None = 0,
    Loop = 0x100,
    PingPong = 0x400,
    PingPongReverse = 0xC00,  // set internally on the way back
};

// vsh.elf: Init 0x3981EC, DampOnce 0x3984F8, DoFunc 0x398748, Step 0x3987DC.
class PAF_API PhTimer {
public:
    enum class State { Delay = 0, Running = 1, Done = 2 };

    PhTimer(const FrameClock& clock, float duration_ms, float delay_ms, Curve curve,
            Repeat repeat = Repeat::None);

    // Advances by the clock's elapsed frames and returns progress, 0 to 1.
    float Step(const FrameClock& clock, float speed = 1.0f);

    float progress() const { return progress_; }
    State state() const { return state_; }

private:
    float DampOnce(float progress) const;
    float DoFunc(float t, float frames) const;

    float duration_;
    float inverse_duration_;
    float elapsed_ = 0.0f;
    float progress_ = 0.0f;
    float damping_ = 0.0f;
    float delay_;
    State state_ = State::Delay;
    Curve curve_;
    Repeat repeat_;
};

}  // namespace paf
