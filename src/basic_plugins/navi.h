#pragma once

#include "paf/view.h"

#include <string>

namespace basic_plugins {

// The buttons of the hint bar, by what they do.
enum class Hint { Enter, Back, Option, View };

namespace navi {

// The row at the bottom of the screen that says what each button does: page_btnnavi of
// system_plugin. docs/research/dialogs.md.

void Open(paf::View& view);  // 0x44A8
// 0x6950 for Enter, 0x67FC for Back, 0x6728 and 0x6654. True if it was shown before.
bool Show(Hint hint, bool show);
// 0x65C8, 0x653C, 0x621C and 0x61C4.
void SetText(Hint hint, std::u16string text);

}  // namespace navi
}  // namespace basic_plugins
