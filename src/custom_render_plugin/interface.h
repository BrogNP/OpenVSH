#pragma once

#include "paf/xm_bar.h"

namespace custom_render {

// Interface 1 of the custom_render_plugin view (table 0x9CC8C). Only the entry
// at 0x10 (0x19C84) exists so far; the firmware identifies the list by widget.
inline constexpr int kInterface = 1;
struct Interface {
    // Numbers are those of icontex.qrc. False if the icon could not be loaded.
    bool (*set_icon)(paf::PhXmBar& bar, int list, int number);
};

}  // namespace custom_render
