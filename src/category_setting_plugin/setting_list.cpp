#include "category_setting_plugin/setting_list.h"

#include <algorithm>
#include <iterator>

namespace category_setting {
namespace {

// Rows with the ids 0x11 to 0x13 (0x9198 to 0x91E8) are for debugging consoles
// and are left out. The order is that of the id list at 0x8624.
constexpr Setting kSettings[] = {
    {7, 0, 0x00, 9, "msg_update", "msg_update_explanation"},
    {8, 0, 0x03, 0, "msg_edyviewer", "msg_edyviewer_explanation"},
    {5, 14, 0x01, 14, "msg_game_setting", "msg_game_setting_explanation"},
    {5, 0, 0x02, 10, "msg_video_setting", "msg_video_setting_explanation"},
    {5, 1, 0x04, 12, "msg_music_setting", "msg_music_setting_explanation"},
    {5, 2, 0x05, 43, "msg_chat_setting", "msg_chat_setting_explanation"},
    {5, 3, 0x06, 13, "msg_console_setting", "msg_console_setting_explanation"},
    {5, 5, 0x07, 24, "msg_theme_settings", "msg_theme_settings_explanation"},
    {5, 6, 0x08, 15, "msg_datetime_setting", "msg_datetime_setting_explanation"},
    {5, 15, 0x09, 57, "msg_power_saving_setting", "msg_power_saving_setting_explanation"},
    {5, 7, 0x0A, 16, "msg_pd_setting", "msg_pd_setting_explanation"},
    {5, 13, 0x10, 11, "msg_printer_settings", "msg_printer_settings_explanation"},
    {5, 8, 0x0B, 17, "msg_display_setting", "msg_display_setting_explanation"},
    {5, 9, 0x0C, 18, "msg_sound_setting", "msg_sound_setting_explanation"},
    {5, 10, 0x0D, 19, "msg_security_setting", "msg_security_setting_explanation"},
    {5, 12, 0x0F, 21, "msg_remoteplay_setting", "msg_remoteplay_setting_explanation"},
    {5, 11, 0x0E, 20, "msg_net_setting", "msg_net_setting_explanation"},
};

// Hidden while another device controls the console.
constexpr int kNotRemote[] = {0x00, 0x03, 0x02, 0x05, 0x06, 0x0A, 0x0B, 0x0E};

}  // namespace

std::vector<const Setting*> RetailSettings(int target_id, bool remote_play) {
    std::vector<const Setting*> rows;
    for (const Setting& setting : kSettings) {
        if (setting.id == 0x03 && target_id != kTargetJapan) continue;
        if (remote_play && std::ranges::find(kNotRemote, setting.id) != std::end(kNotRemote)) {
            continue;
        }
        rows.push_back(&setting);
    }
    return rows;
}

}  // namespace category_setting
