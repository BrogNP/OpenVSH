#pragma once

#include "paf/view.h"

namespace xmb {

// The parts of the XMB's state in use so far. See docs/research/settings.md.
inline constexpr unsigned kDepth = 0x0F;  // how many submenus deep
inline constexpr unsigned kShown = 0x40, kVisibility = 0x1C0;
// Other things that take the place of the XMB while its bar stays where it is. Only a
// question about the focused row exists so far, which keeps the icon of that row.
inline constexpr unsigned kQuestion = 0x400, kAside = 0xE00;
inline constexpr unsigned kLogin = 0x1000;  // in the mask: the looks for changing the user

// Interface 'XMB2' of the xmb_plugin view.
inline constexpr int kInterface = 0x584D4232;
enum Command {
    kReturn = 2,  // from every submenu to the bar
    kShow = 0x10,
    kShowAfterRestart = 0x11,
    kReportFocus = 0x12,
};
struct Interface {
    void (*command)(int command);
    unsigned (*state)();                                // +0x10
    void (*set_state)(unsigned value, unsigned mask);  // +0x1C, 0x2838
};

// The plugins that 'XMM0' can load, by the firmware's numbers.
enum Module {
    kUser = 4,
    kSysconf = 5,
    kNetconf = 6,
    kSoftwareUpdate = 7,
    kEdy = 8,
    kFriendIm = 0x1E,
    kNpSignIn = 0x23,
    kProfile = 0x27,
};

// Interface 'XMM0' (table 0x1A950).
inline constexpr int kModuleInterface = 0x584D4D30;
using ModuleLoaded = void (*)(bool ok, const void* argument);
struct ModuleInterface {
    bool (*is_loaded)(int module);                                               // +8
    void (*load)(int module, ModuleLoaded loaded, const void* argument);  // +0x10
    void (*unload)(int module);                                                  // +0x14
};

// For other plugins. Null if xmb_plugin is not loaded.
template <typename T>
const T* Get(int interface) {
    const paf::View* const view = paf::View::Find("xmb_plugin");
    return view ? static_cast<const T*>(view->GetInterface(interface)) : nullptr;
}

}  // namespace xmb
