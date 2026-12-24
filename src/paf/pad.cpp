#include "paf/pad.h"

#include "paf/key_repeat.h"

#include <cmath>
#include <cstdlib>

namespace paf {
namespace {

constexpr int kDeadZone = 37;  // 0x6FDA60
constexpr int kMoved = 0x18;   // squared, for the stick to count as touched

constexpr std::uint32_t kVertical = pad::Up | pad::Down;
constexpr std::uint32_t kHorizontal = pad::Left | pad::Right;
constexpr std::uint32_t kDirections = kVertical | kHorizontal;

// Cuts out the middle and stretches the rest over the whole range.
void RemoveDeadZone(int& x, int& y) {
    const int squared = x * x + y * y;
    if (squared <= kDeadZone * kDeadZone) {
        x = y = 0;
        return;
    }
    const float part = static_cast<float>(kDeadZone) / std::sqrt(static_cast<float>(squared));
    for (int* const axis : {&x, &y}) {
        *axis -= static_cast<int>(static_cast<float>(*axis) * part);
        *axis = *axis * 128 / (128 - kDeadZone);
    }
}

// Like the firmware, looks at the previous frame too.
bool Touched(const PadState& state) {
    return state.buttons != 0 || state.stick_x != 0 || state.stick_y != 0;
}

}  // namespace

void PadReader::Read(Pad& pad, const PadState& raw) {
    pad.before = pad.now;
    pad.now = raw;
    RemoveDeadZone(pad.now.stick_x, pad.now.stick_y);

    std::uint32_t stick = 0;
    const auto direction = [&](int value, int& need, std::uint32_t less, std::uint32_t more) {
        if (std::abs(value) < need) {
            need = kStickPress;
            return;
        }
        need = kStickHold;
        stick |= value > 0 ? more : less;
    };
    direction(pad.now.stick_x, pad.need_x, pad::Left, pad::Right);
    direction(pad.now.stick_y, pad.need_y, pad::Up, pad::Down);

    // What was held stays until all of it is let go. Otherwise up and down win over
    // left and right, except between directions of the stick itself.
    std::uint32_t& buttons = pad.now.buttons;
    buttons |= stick;
    const std::uint32_t held = buttons & kDirections;
    const std::uint32_t before = pad.before.buttons & kDirections;
    if (before & held) {
        buttons = (buttons & ~kDirections) | before;
        return;
    }
    if ((buttons & kVertical) && (buttons & kHorizontal)) buttons &= ~kHorizontal;
    if ((buttons & stick) && (buttons & held)) buttons = (buttons & ~stick) | held;
}

std::uint32_t PadReader::Update(std::span<const PadState> pads) {
    pads_.resize(pads.size());
    for (std::size_t i = 0; i < pads.size(); ++i) Read(pads_[i], pads[i]);

    const auto count = static_cast<int>(pads_.size());
    const auto in_use = [&](int i) { return Touched(pads_[i].now) || Touched(pads_[i].before); };
    if (active_ >= count || (active_ >= 0 && !in_use(active_))) active_ = -1;
    for (int i = 0; i < count && active_ < 0; ++i) {
        if (in_use(i)) active_ = i;
    }
    // A new press takes over, on the first of several gamepads.
    for (int i = count; i-- > 0;) {
        const PadState &now = pads_[i].now, &before = pads_[i].before;
        const int x = now.stick_x - before.stick_x, y = now.stick_y - before.stick_y;
        if ((now.buttons & ~before.buttons) || x * x + y * y > kMoved) active_ = i;
    }
    return active_ < 0 ? 0 : pads_[active_].now.buttons;
}

}  // namespace paf
