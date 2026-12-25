#pragma once

#include "paf/export.h"

#include <array>
#include <cstdint>
#include <vector>

namespace paf {

// PAF keycodes, from the table at 0x6FD63C. Circle maps to Decide and Cross to
// Cancel there; KeyRepeat::SetKeyAssign swaps them.
enum class Keycode : std::uint32_t {
    Up = 0x01, Down = 0x02, Left = 0x03, Right = 0x04,
    Decide = 0x1B, Cancel = 0x1C, ContextMenu = 0x1D, Square = 0x1E,
    L1 = 0x1F, R1 = 0x20, L2 = 0x21, R2 = 0x22,
    L3 = 0x23, R3 = 0x24, Start = 0x25, Select = 0x26,
};

// Button bits as cellPad reports them.
namespace pad {
inline constexpr std::uint32_t Select = 0x1, L3 = 0x2, R3 = 0x4, Start = 0x8, Up = 0x10,
                               Right = 0x20, Down = 0x40, Left = 0x80, L2 = 0x100, R2 = 0x200,
                               L1 = 0x400, R1 = 0x800, Triangle = 0x1000, Circle = 0x2000,
                               Cross = 0x4000, Square = 0x8000;
}

struct KeyEvent {
    Keycode code;
    bool pressed;
    bool repeat;
    bool operator==(const KeyEvent&) const = default;
};

// Turns held buttons into key events. vsh.elf: PafPostPadKeycodes 0x428DE8.
class PAF_API KeyRepeat {
public:
    // The shell's own, or null. It must outlive the widgets.
    static KeyRepeat* Current();
    static void SetCurrent(KeyRepeat* keys);

    // Which button decides. The other one cancels. vsh.elf:
    // InputDevice_SetKeyAssign 0x426298.
    enum class KeyAssign { CircleDecides, CrossDecides };
    void SetKeyAssign(KeyAssign assign) { assign_ = assign; }
    KeyAssign key_assign() const { return assign_; }

    // While locked, buttons are not read. Locks add up. 0x427010 and 0x426FBC.
    void Lock() { ++locks_; }
    void Unlock() { if (locks_ > 0) --locks_; }

    static constexpr float kDefaultDelayMs = 296.0f;
    static constexpr float kDefaultIntervalMs = 46.0f;

    // A frame reports either every release, or one new press, or one repeat, in
    // that order of preference.
    std::vector<KeyEvent> Update(std::uint32_t buttons, float frame_ms);

    // Lists change this while scrolling. 0x427ED8.
    void Set(float delay_ms, float interval_ms) {
        delay_ = delay_ms;
        interval_ = interval_ms;
    }

private:
    std::vector<KeyEvent> Read(std::uint32_t buttons, float frame_ms);

    KeyAssign assign_ = KeyAssign::CircleDecides;
    int locks_ = 0;
    std::uint32_t held_ = 0;
    std::array<float, 16> timers_{};
    float delay_ = kDefaultDelayMs;
    float interval_ = kDefaultIntervalMs;
};

}  // namespace paf
