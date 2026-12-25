#pragma once

#include "custom_render_plugin/particles.h"
#include "paf/view.h"
#include "paf/xm_bar.h"

namespace custom_render {

// Interface 1 of the custom_render_plugin view (table 0x9CC8C). The icons are its
// entry at 0x10 (0x19C84); the firmware identifies the list or row by widget. The
// rest are events sent through its entry at 8 (0x15330).
inline constexpr int kInterface = 1;
struct Interface {
    // Numbers are those of icontex.qrc. False if the icon could not be loaded.
    bool (*set_icon)(paf::PhXmBar& bar, int list, int number);
    bool (*set_item_icon)(paf::PhXmItem& item, int number);
    // Event 0, sub-event 9: the menu moved a step.
    void (*menu_step)(Particles::Direction direction);
    // Event 0, sub-events 2 and 3: fades the background in or out.
    void (*fade_background)(float ms, bool show);
    // Event 0, sub-event 6: the colour the user chose, 0 for the clock's or 1 to 12.
    void (*set_colour)(int colour);
    // Event 1, sub-event 0: plays the boot sequence. The view sends message 0 to
    // its listener when it is time to show the XMB. False if it cannot play.
    bool (*start_cold_boot)();
};

// For other plugins. False also if this one is not loaded.
inline bool SetItemIcon(paf::PhXmItem& item, int number) {
    const paf::View* const view = paf::View::Find("custom_render_plugin");
    const auto* render =
        view ? static_cast<const Interface*>(view->GetInterface(kInterface)) : nullptr;
    return render && render->set_item_icon(item, number);
}

inline void MenuStep(Particles::Direction direction) {
    const paf::View* const view = paf::View::Find("custom_render_plugin");
    const auto* render =
        view ? static_cast<const Interface*>(view->GetInterface(kInterface)) : nullptr;
    if (render) render->menu_step(direction);
}

inline void SetColour(int colour) {
    const paf::View* const view = paf::View::Find("custom_render_plugin");
    const auto* render =
        view ? static_cast<const Interface*>(view->GetInterface(kInterface)) : nullptr;
    if (render) render->set_colour(colour);
}

inline void FadeBackground(float ms, bool show) {
    const paf::View* const view = paf::View::Find("custom_render_plugin");
    const auto* render =
        view ? static_cast<const Interface*>(view->GetInterface(kInterface)) : nullptr;
    if (render) render->fade_background(ms, show);
}

}  // namespace custom_render
