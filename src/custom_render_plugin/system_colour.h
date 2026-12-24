#pragma once

#include <array>
#include <ctime>

namespace custom_render {

// The colour of the system's panels at a time: that of the month by day, and a grey
// by night. The music player's background can add its own, which is not done.
// 0x10900.
std::array<float, 4> SystemColourAt(const std::tm& now);

}  // namespace custom_render
