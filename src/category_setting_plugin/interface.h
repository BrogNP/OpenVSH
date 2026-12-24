#pragma once

#include "paf/xm_list.h"

namespace category_setting {

// 'CAT0' of the category_setting_plugin view (table 0x8E24). Only one entry
// exists so far.
inline constexpr int kInterface = 0x43415430;
struct Interface {
    // Fills the Settings category. A negative index means the first row. 0x6D08.
    void (*create)(paf::PhXmList& list, int index);
};

}  // namespace category_setting
