#pragma once

#include "explore_plugin/category.h"
#include "paf/view.h"
#include "paf/xm_list.h"

namespace explore {

// Fills in the widget for a row, using the class behind its type. Logs and
// leaves it empty if that type is not implemented.
void BuildRow(paf::PhXmItem& item, const Row& row, const paf::View& view);

// custom_render_plugin's number for a name such as WNT_XmbItemAlbum. 0x73320.
int IconNumber(std::string_view notation);

}  // namespace explore
