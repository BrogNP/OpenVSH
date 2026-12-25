#pragma once

#include <array>

namespace custom_render {

// The colour of the system's panels at a time, `day_fraction` of a day after midnight:
// that of the month by day, and a grey by night. The music player's background can add its own, which is not done.
// 0x10900.
std::array<float, 4> SystemColourAt(float day_fraction, int month, int day);

}  // namespace custom_render
