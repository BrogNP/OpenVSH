#pragma once

#include "paf/view.h"

namespace basic_plugins::busy {

// The round clock with hands beside the status strip: page_busy of system_plugin.
// The console also spins its hands while it is busy (entries 0x44 and 0x48 of the
// interface), which nothing here has a use for yet.

void Open(paf::View& view);  // 0x44A8
void ShowClock(bool show);   // 0x3824

}  // namespace basic_plugins::busy
