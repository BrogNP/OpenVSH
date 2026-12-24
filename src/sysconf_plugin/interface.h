#pragma once

namespace sysconf {

// Interface 1 of the sysconf_plugin view. Only its first entry exists so far.
inline constexpr int kInterface = 1;
struct Interface {
    // Opens a settings page by its number (0xCF228). If that page has not been
    // built, unloads the plugin again and returns false.
    bool (*open)(int page);
};

}  // namespace sysconf
