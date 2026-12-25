#pragma once

#include "paf/view.h"

#include <span>

namespace sysconf {

// Handlers for the events of page_theme_config, and of page_optionmenu, which the
// colours use.
std::span<const paf::ViewEvent> ThemeConfigEvents();

}  // namespace sysconf
