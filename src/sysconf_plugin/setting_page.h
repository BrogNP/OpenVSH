#pragma once

#include "paf/view.h"
#include "paf/xm_list.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace sysconf {

// What the settings pages share.

// A page's list: where it goes, its arrow, and how it appears. 0xCE5C4.
void SetUpList(paf::View& view, paf::PhXmList& list, int count, int current);

// Fills in a row. 0xCE300 and 0xCCAD0. A setting without a value has none.
void SetRow(paf::PhXmItem& item, std::u16string_view title,
            const std::optional<std::u16string>& value);

// Replaces a row's value, unless the title is in its way. 0xCCAD0.
void SetValue(paf::PhXmItem& item, std::u16string_view value);

// Shows a text under the focused row, and takes it from the row it was on.
// 0xA89C8.
void SetExplanation(paf::View& view, paf::PhXmList& list, const char* name, int before = -1);

// The text of a choice on a page of options. Nothing if there is no such page.
// 0xCE1D4.
std::optional<std::u16string> OptionText(const paf::View& view, std::string_view page,
                                         std::size_t choice);

// The page is ready: the rows can be used. 0xCD31C.
void ActivateList(paf::PhXmList& list);

// Opens a page of options for the focused row in the panel at the side, and dims the
// list. Nothing happens while another panel is there. 0xC4D8C and 0xCC5D0.
void OpenOptions(paf::View& view, paf::PhXmList& list, std::string_view options);
// The part of it that is not the panel, for rows that fill the panel themselves.
void DimList(paf::PhXmList& list);
// Closes it again and goes back to the list on `page`. 0xCF404, 0xCDC40, 0xA8D34.
void CloseOptions(paf::View& view, paf::PhXmList& list, std::string_view options,
                  std::string_view page);

// Leaves the submenu for the XMB. `slot` is where category_setting_plugin remembers
// the row. 0xC4318 and 0xCF048.
void Close(const paf::PhXmList& list, int slot);
// 0xCC790.
int RememberedRow(int slot);

// Tells the sparkles that the focus moved. 0xC5DD8.
void StepEffect(int now, int before);

}  // namespace sysconf
