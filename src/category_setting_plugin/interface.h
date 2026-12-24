#pragma once

#include "paf/xm_list.h"

namespace category_setting {

// 'CAT0' of the category_setting_plugin view (table 0x8E24). Every category has
// this interface in the firmware; only the entries used so far are here.
inline constexpr int kInterface = 0x43415430;
struct Interface {
    // Fills the Settings category. A negative index means the first row. 0x6D08.
    void (*create)(paf::PhXmList& list, int index);
    // The state of the XMB changed. `state` and `mask` are those of xmb::Interface.
    // +0x44, 0x6908.
    void (*on_state)(float ms, unsigned state, unsigned mask);
    // A submenu is about to open: +0x58, 0x47A8. The last one closed: +0x5C, 0x702C.
    void (*release_labels)();
    void (*restore_labels)();
};

// Interface 1: the row last focused in each submenu, by a number that the submenu's
// plugin chooses.
inline constexpr int kRowInterface = 1;
struct RowInterface {
    void (*set)(int submenu, int row);  // +4
    int (*get)(int submenu);            // +8
};

}  // namespace category_setting
