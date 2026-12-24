#pragma once

#include "paf/export.h"

#include <cstdint>
#include <span>
#include <vector>

namespace paf {

// What a gamepad reports: buttons as paf::pad bits, and the left stick from -128 to
// 127 with y pointing down.
struct PadState {
    std::uint32_t buttons = 0;
    int stick_x = 0, stick_y = 0;
};

// How far the stick has to go before a direction counts, and to keep it. 0x6FDA5C
// and 0x6FDA58.
inline constexpr int kStickPress = 70, kStickHold = 66;

// Chooses the gamepad in use and lets its left stick stand in for the directional
// buttons. vsh.elf: 0x444190 and the function that calls it.
class PAF_API PadReader {
public:
    // Every gamepad, always in the same order. Returns the buttons of the one in use.
    std::uint32_t Update(std::span<const PadState> pads);
    int active() const { return active_; }  // -1 while none is touched

private:
    struct Pad {
        PadState now, before;
        int need_x = kStickPress, need_y = kStickPress;
    };
    static void Read(Pad& pad, const PadState& raw);

    std::vector<Pad> pads_;
    int active_ = -1;
};

}  // namespace paf
