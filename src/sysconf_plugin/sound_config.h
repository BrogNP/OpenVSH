#pragma once

#include "paf/view.h"

#include <span>

namespace sysconf {

// Handlers for the events of page_sound_config, from the table at 0x1545C4.
std::span<const paf::ViewEvent> SoundConfigEvents();

}  // namespace sysconf
