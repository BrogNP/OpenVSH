#pragma once

#include "paf/layout_table.h"
#include "paf/widget.h"

// osk_plugin.sprx: the window with a title and the text around the on-screen keyboard.
namespace osk_plugin {

inline constexpr const char* kView = "osk";

// 0x4D98: the window is in the middle of the screen. Its top left corner.
inline constexpr paf::Vec3 kCorner{-936.0f / 2, 502.0f / 2, 0.0f};

// The top left corner of the keys, by the size of `panel_marker` (0x14A10).
inline paf::Vec3 PanelCorner() {
    const paf::LayoutTable& table = paf::LayoutTable::Current();
    return {kCorner.x + table.Grid(0xB9D), kCorner.y - table.Grid(0xB9E), 0.0f};
}

}  // namespace osk_plugin
