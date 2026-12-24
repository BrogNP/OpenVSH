#pragma once

#include "paf/view.h"

namespace basic_plugins {

// The view callbacks of this module's plugins, by interface number. The table
// for 1 is at 0x4DD38 and the others follow it.
inline constexpr int kSystemCallbacks = 1;
inline constexpr int kMsgDialogCallbacks = 2;
inline constexpr int kImposeCallbacks = 3;

// Interface 1 of the system_plugin view (table 0x4DD78). Only the entry at 0x20
// (0x852C) exists so far.
inline constexpr int kSystemInterface = 1;
struct SystemInterface {
    // Fades the background in or out.
    void (*show_background)(float ms, bool show);
};

inline void ShowBackground(float ms, bool show) {
    const paf::View* const view = paf::View::Find("system_plugin");
    const auto* system =
        view ? static_cast<const SystemInterface*>(view->GetInterface(kSystemInterface)) : nullptr;
    if (system) system->show_background(ms, show);
}

// The menu sounds, such as snd_cursor, are in the resource of system_plugin.
inline void PlaySound(std::string_view name) {
    if (paf::View* const view = paf::View::Find("system_plugin")) view->PlaySound(name);
}

}  // namespace basic_plugins
