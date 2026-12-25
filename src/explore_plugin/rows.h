#pragma once

#include "explore_plugin/category.h"
#include "paf/view.h"
#include "paf/xm_list.h"

#include <optional>
#include <string>

namespace explore {

// Fills in the widget for a row, using the class behind its type. Logs and
// leaves it empty if that type is not implemented.
void BuildRow(paf::PhXmItem& item, const Row& row, const paf::View& view);

// What a row gains when it is focused, and loses again: the balloon and the unread
// messages of a friend, and what the friend is doing. 0xF8498, 0xF927C and 0x1804B0.
void FocusRow(paf::PhXmItem& item, const Row& row, const paf::View& view);
void UnfocusRow(paf::PhXmItem& item, const Row& row);

// The string for when an offline friend was last there, with its %1. 0xF6598.
struct LastSeen {
    const char* text;
    long long number;
};
LastSeen DescribeLastSeen(long long minutes);

// Parts that the kinds of rows share.
std::optional<gfx::TextureId> MakeTexture(const std::string& name, const paf::View& view);
// The size of most icons, and where every row's text starts.
void SetSizes(paf::PhXmItem& item);
void SetTexture(paf::PhXmItem& item, const std::string& name, const paf::View& view, bool fade);
void SetTitle(paf::PhXmItem& item, const std::string& name, const paf::View& view);

// friend_rows.cpp.
void BuildFriend(paf::PhXmItem& item, const Row& row, const paf::View& view);
void BuildMe(paf::PhXmItem& item, const Row& row, const paf::View& view);
void BuildMessage(paf::PhXmItem& item, const Row& row, const paf::View& view);

// custom_render_plugin's number for a name such as WNT_XmbItemAlbum. 0x73320.
int IconNumber(std::string_view notation);

}  // namespace explore
