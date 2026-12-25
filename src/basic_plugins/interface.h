#pragma once

#include "basic_plugins/navi.h"
#include "paf/view.h"

#include <array>
#include <string>
#include <utility>

namespace basic_plugins {

// The view callbacks of this module's plugins, by interface number. The table
// for 1 is at 0x4DD38 and the others follow it.
inline constexpr int kSystemCallbacks = 1;
inline constexpr int kMsgDialogCallbacks = 2;
inline constexpr int kImposeCallbacks = 3;

// Interface 1 of the system_plugin view (table 0x4DD78), with the entries at 8
// (0x394), 0xC (0x3C0), 0x20 (0x852C) and 0x50 (0x3824).
inline constexpr int kSystemInterface = 1;
using Colour = std::array<float, 4>;
struct SystemInterface {
    // The colour of the system's own panels. custom_render_plugin sets it.
    Colour (*colour)();
    void (*set_colour)(const Colour& colour);
    // Fades the background in or out.
    void (*show_background)(float ms, bool show);
    // Shows the theme of the user who is logged in. Only its colour exists.
    void (*load_theme)();
    // Fades in or out the clock with hands at the top right.
    void (*show_clock)(bool show);
    // The hint bar at the bottom.
    bool (*show_hint)(Hint hint, bool show);
    void (*set_hint_text)(Hint hint, std::u16string text);
};

// Null if it is not loaded.
inline const SystemInterface* System() {
    const paf::View* const view = paf::View::Find("system_plugin");
    return view ? static_cast<const SystemInterface*>(view->GetInterface(kSystemInterface))
                : nullptr;
}

inline void ShowBackground(float ms, bool show) {
    if (const auto* const system = System()) system->show_background(ms, show);
}

inline void LoadTheme() {
    if (const auto* const system = System()) system->load_theme();
}

inline void ShowHint(Hint hint, bool show) {
    if (const auto* const system = System()) system->show_hint(hint, show);
}

inline void SetHintText(Hint hint, std::u16string text) {
    if (const auto* const system = System()) system->set_hint_text(hint, std::move(text));
}

// A string of system_plugin, such as msg_enter: vsh::GetString_Enter and its like.
inline std::u16string String(std::string_view name) {
    const paf::View* const view = paf::View::Find("system_plugin");
    return view ? view->GetString(name).value_or(u"") : u"";
}

// The menu sounds, such as snd_cursor, are in the resource of system_plugin.
inline void PlaySound(std::string_view name) {
    if (paf::View* const view = paf::View::Find("system_plugin")) view->PlaySound(name);
}

}  // namespace basic_plugins
