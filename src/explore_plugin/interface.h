#pragma once

#include "paf/xm_bar.h"

#include <cstdint>

namespace explore {

// 'CAT0' of the explore_plugin view (table 0x27A440). Only these entries exist so far.
inline constexpr int kInterface = 0x43415430;
struct Interface {
    // Fills every category except Settings, starting with the selected one.
    // 0x1BFD8.
    void (*load)(paf::PhXmBar& bar);
    // The XMB is in a new state, whose changes take this long. +0x44, 0x1C7D4.
    void (*on_state)(paf::PhXmBar& bar, float ms, unsigned state, unsigned mask);
    // Lists the users again and moves to this one. Interface 1, +0x14 there, with the
    // words focus_segment_index.
    void (*show_users)(std::uint32_t focus);
};

}  // namespace explore
