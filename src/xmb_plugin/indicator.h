#pragma once

#include "paf/view.h"

namespace xmb::indicator {

// The strip with the clock at the top right: page_xmb_indicator. Its icons and
// messages all come from the network, so they stay hidden.

// Opens the page. 0xCB44.
void Open(paf::View& view);
// 0xC4C0 and 0xC4B0, with 0xBC08.
void Show(bool show, float ms);

}  // namespace xmb::indicator
