#pragma once

#include "paf/export.h"

#include <ctime>

namespace platform {

// The time on the user's clock, which decides the wave's colours.
PAF_API std::tm LocalTime();

// Makes LocalTime start from another moment and run on from there, for testing.
// Fields as in std::tm, in local time.
void SetLocalTime(std::tm start);

}  // namespace platform
