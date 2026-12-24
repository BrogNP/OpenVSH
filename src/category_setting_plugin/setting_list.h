#pragma once

#include <span>
#include <vector>

namespace category_setting {

// A row of Settings. Table 0x8F40.
struct Setting {
    int plugin;    // that makes the submenu; see xmb_plugin's kModules
    int argument;  // which of the plugin's submenus
    int id;
    int icon;           // of custom_render_plugin, or 0 for the image tex_edy
    const char* title;  // in the view's resource
    const char* description;
};

// The target id that vsh reads from the console's product code. Edy, a payment
// service, only exists on Japanese consoles.
inline constexpr int kTargetJapan = 0x83;

// The rows a retail console shows, in order. 0x596C.
std::vector<const Setting*> RetailSettings(int target_id, bool remote_play);

}  // namespace category_setting
