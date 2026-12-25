#pragma once

namespace npsignin {

// Interface 1 of the npsignin_plugin view. The firmware's takes arguments that
// explore_plugin packs into the view (0x1913FC); here it is a function.
inline constexpr int kInterface = 1;
struct Interface {
    void (*open)();  // the page that asks for the sign-in ID
};

}  // namespace npsignin
