#include "paf/key_repeat.h"

namespace paf {
namespace {

struct Mapping {
    Keycode code;
    std::uint32_t mask;
};

// Firmware order; it decides which button wins when several change at once.
constexpr std::array<Mapping, 16> kMappings{{
    {Keycode::Up, pad::Up},           {Keycode::Down, pad::Down},
    {Keycode::Left, pad::Left},       {Keycode::Right, pad::Right},
    {Keycode::Decide, pad::Circle},   {Keycode::Cancel, pad::Cross},
    {Keycode::ContextMenu, pad::Triangle}, {Keycode::Square, pad::Square},
    {Keycode::L1, pad::L1},           {Keycode::L2, pad::L2},
    {Keycode::R1, pad::R1},           {Keycode::R2, pad::R2},
    {Keycode::Select, pad::Select},   {Keycode::Start, pad::Start},
    {Keycode::L3, pad::L3},           {Keycode::R3, pad::R3},
}};

KeyRepeat* g_current = nullptr;

}  // namespace

KeyRepeat* KeyRepeat::Current() { return g_current; }
void KeyRepeat::SetCurrent(KeyRepeat* keys) { g_current = keys; }

std::vector<KeyEvent> KeyRepeat::Update(std::uint32_t buttons, float frame_ms) {
    if (locks_ > 0) return {};
    if (assign_ == KeyAssign::CrossDecides) {
        const std::uint32_t others = buttons & ~(pad::Circle | pad::Cross);
        buttons = others | (buttons & pad::Circle ? pad::Cross : 0u) |
                  (buttons & pad::Cross ? pad::Circle : 0u);
    }
    return Read(buttons, frame_ms);
}

std::vector<KeyEvent> KeyRepeat::Read(std::uint32_t buttons, float frame_ms) {
    if (const std::uint32_t released = held_ & ~buttons) {
        std::vector<KeyEvent> events;
        for (std::size_t i = 0; i < kMappings.size(); ++i) {
            if (!(released & kMappings[i].mask)) continue;
            held_ &= ~kMappings[i].mask;
            timers_[i] = 0.0f;
            events.push_back({kMappings[i].code, false, false});
        }
        return events;
    }
    if (const std::uint32_t pressed = buttons & ~held_) {
        for (std::size_t i = 0; i < kMappings.size(); ++i) {
            if (!(pressed & kMappings[i].mask)) continue;
            held_ |= kMappings[i].mask;
            timers_[i] = -1.0f;
            return {{kMappings[i].code, true, false}};
        }
    }
    // Negative timers wait for the first repeat; positive ones time the rest.
    for (std::size_t i = 0; i < kMappings.size(); ++i) {
        if (!(held_ & kMappings[i].mask)) continue;
        float& timer = timers_[i];
        const bool waiting = timer < 0.0f;
        timer += waiting ? -frame_ms : frame_ms;
        if (waiting ? timer <= -delay_ : timer >= interval_) {
            timer = 0.0f;
            return {{kMappings[i].code, true, true}};
        }
    }
    return {};
}

}  // namespace paf
