#include "explore_plugin/rows.h"

#include "custom_render_plugin/interface.h"
#include "paf/custom_render.h"
#include "paf/layout_table.h"
#include "paf/log.h"
#include "paf/png.h"
#include "paf/timer.h"
#include "paf/unicode.h"
#include "platform/path_resolver.h"
#include "xuser/users.h"

#include <cstdlib>
#include <map>
#include <optional>
#include <string>

namespace explore {
namespace {

using Text = paf::PhXmItem::Text;

constexpr float kIconFadeMs = 200.0f;  // 0x270CB0, 0x271D74, 0x271D94, 0x271E74

// 0x27C088.
constexpr struct {
    std::string_view name;
    int number;
} kIcons[] = {
    {"WNT_XmbListPhoto", 0x03},           {"WNT_XmbListMusic", 0x04},
    {"WNT_XmbListVideo", 0x05},           {"WNT_XmbItemOnlineManual", 0x1F},
    {"WNT_XmbItemChat", 0x22},            {"WNT_XmbItemMediaServerSearch", 0x24},
    {"WNT_XmbItemPRemo", 0x25},           {"WNT_XmbItemPlaylist", 0x26},
    {"WNT_XmbItemPlaylistAdd", 0x27},     {"WNT_XmbItemBrowser", 0x29},
    {"WNT_XmbItemUser", 0x2A},            {"WNT_XmbItemFriendBlock", 0x2C},
    {"WNT_XmbItemFriendPlayer", 0x2D},    {"WNT_XmbItemFriendAdd", 0x2E},
    {"WNT_XmbItemFriendAccountManagement", 0x30},
    {"WNT_XmbItemFriendMessageBox", 0x31},
    {"WNT_XmbItemFriendMessageBoxReceived", 0x32},
    {"WNT_XmbItemFriendMessageBoxSent", 0x33},
    {"WNT_XmbItemFriendMessageCreate", 0x34},
    {"WNT_XmbItemPowerOff", 0x37},        {"WNT_XmbItemInetSearch", 0x38},
    {"WNT_XmbItemAlbum", 0x3F},           {"WNT_XmbItemSavePS3", 0x40},
    {"WNT_XmbItemSavePS12", 0x41},        {"WNT_XmbItemSavedataMinis", 0x43},
    {"WNT_XmbItemChatRoomText", 0x42},    {"WNT_XmbItemTrophy", 0x28},
    {"WNT_XmbItemVideoNew", 0x45},
};

// Icons with a size of their own give it in units of factor 5.
void SetIconUnits(paf::PhXmItem& item, float width, float height) {
    const paf::LayoutTable& table = paf::LayoutTable::Current();
    item.SetIconSize({table.Resolve(0x50000, width), table.Resolve(0x50000, height), 0.0f});
}

void BuildGlass(paf::PhXmItem& item, const char* title, int icon, const paf::View& view) {
    SetTitle(item, title, view);
    custom_render::SetItemIcon(item, icon);
    SetSizes(item);
}

void BuildStore(paf::PhXmItem& item, const paf::View& view) {
    SetTitle(item, "msg_ps3_portal", view);
    SetTexture(item, "item_tex_ps_store", view, true);
    SetSizes(item);
    SetIconUnits(item, 160.0f, 160.0f);
}

// Title and icon come from the file. 0x85320 for folders, 0x8B894 and 0x19A0D4.
void BuildDescribed(paf::PhXmItem& item, const Row& row, const paf::View& view) {
    if (const auto title = row.attribute("title_rsc"); !title.empty()) {
        SetTitle(item, std::string(title), view);
    }
    if (const auto notation = row.attribute("icon_notation"); !notation.empty()) {
        custom_render::SetItemIcon(item, IconNumber(notation));
    } else if (const auto icon = row.attribute("icon_rsc"); !icon.empty()) {
        SetTexture(item, std::string(icon), view, true);
    }
    SetSizes(item);
}

void BuildFolder(paf::PhXmItem& item, const Row& row, const paf::View& view) {
    const auto alpha = [&](const char* name) {
        const std::string text(row.attribute(name));
        return text.empty() ? 1.0f : std::strtof(text.c_str(), nullptr);
    };
    item.SetUnfocusedAlpha(Text::Title, alpha("fo_lbl_alpha"));
    item.SetUnfocusedAlpha(Text::Description, alpha("fo_lbl2_alpha"));
    BuildDescribed(item, row, view);
}

// A folder that belongs to the user, whose name it shows.
void BuildUserFolder(paf::PhXmItem& item, const Row& row, const paf::View& view) {
    BuildFolder(item, row, view);
    const auto* const users = xuser::Users::Current();
    const xuser::User* const user = users ? users->Find(0) : nullptr;
    if (!user) return;
    if (const auto name = paf::Utf16(user->name)) item.SetText(Text::Description, *name);
}

// 0x198AD0. Its icon replaces the one the file names.
void BuildTrophy(paf::PhXmItem& item, const Row& row, const paf::View& view) {
    Row described = row;
    described.attributes.erase("icon_rsc");
    BuildFolder(item, described, view);
    custom_render::SetItemIcon(item, 0x28);
}

// 0x8E164. The row without an id creates a user.
void BuildUser(paf::PhXmItem& item, const Row& row, const paf::View& view) {
    const paf::LayoutTable& table = paf::LayoutTable::Current();
    // Rows are narrower while nobody is logged in (item class 0xC).
    const auto* const users = xuser::Users::Current();
    if (!users || users->logged_in() == 0) item.SetTitleWidth(table.Grid(0x3A));
    if (row.attribute("id").empty()) {
        BuildGlass(item, "msg_new_user_create", 0x2A, view);
        item.FadeInIcon(kIconFadeMs, paf::FrameClock::Current());
        return;
    }
    if (const auto name = paf::Utf16(row.attribute("name"))) item.SetText(Text::Title, *name);
    item.SetTextX(table.Grid(0x12E));
    const std::string avatar(row.attribute("avatar"));
    if (!avatar.empty() && MakeTexture(avatar, view)) {
        // 0x8FF2C, which fits other shapes in. The console's own pictures are all square,
        // with a wide clear edge.
        item.SetIconSize({table.Grid(0x10F), table.Grid(0x115), 0.0f});
        SetTexture(item, avatar, view, true);
    } else {
        item.SetIconSize({table.Grid(0x12C), table.Grid(0x12D), 0.0f});
        if (const auto shadow = MakeTexture("user_tex_load_shadow", view)) item.SetShadow(*shadow);
        SetTexture(item, "user_tex_load", view, false);
    }
    if (row.attribute("logged_in").empty()) return;
    if (const auto badge = MakeTexture("tex_indi_Me", view)) {
        item.SetBadge(*badge, {table.Grid(0x160), table.Grid(0x142), 0.0f});
    }
}

// 0x175FC8 and 0x175B74.
void BuildPhotoGallery(paf::PhXmItem& item, const Row&, const paf::View& view) {
    SetTitle(item, "msg_photo_gallery", view);
    SetTexture(item, "/dev_flash/vsh/resource/explore/icon/hakoniwa.png", view, false);
    SetSizes(item);
}

// 0x18A41C.
void BuildPlus(paf::PhXmItem& item, const Row&, const paf::View& view) {
    SetTitle(item, "msg_ps_plus_psn", view);
    SetTexture(item, "tex_ps_plus_invitation", view, true);
    SetSizes(item);
    SetIconUnits(item, 160.0f, 160.0f);
}

// 0x186A98, for the kinds that this console can show.
void BuildSignUp(paf::PhXmItem& item, const Row& row, const paf::View& view) {
    const auto kind = row.attribute("info");
    if (kind == "commerce_new") {
        BuildStore(item, view);
    } else if (kind == "regcam_reg") {
        const auto account = row.attribute("account");
        SetSizes(item);
        if (account == "signed_in") {
            SetTitle(item, "msg_account_manage", view);
            custom_render::SetItemIcon(item, 0x30);
            item.FadeInIcon(kIconFadeMs, paf::FrameClock::Current());
            if (const auto text = view.GetString("msg_can_change_psn_account_psstore_setteing")) {
                item.SetText(Text::Description, *text);
            }
            return;
        }
        SetTitle(item, account == "signing_in" ? "msg_sigining_in2"
                       : account.empty()       ? "msg_signup"
                                               : "msg_signin", view);
        SetTexture(item, account == "signing_in" ? "tex_Signing_In"
                         : account.empty()       ? "tex_Sign_Up"
                                                 : "tex_Sign_In", view, true);
    } else if (kind == "me") {
        BuildMe(item, row, view);
    } else {
        paf::Log("explore_plugin: sign-up row {} is not implemented", kind);
    }
}

// 0x19B98C and 0x19BB68, before anything arrives from the network.
void BuildWelcome(paf::PhXmItem& item, const Row& row, const paf::View& view) {
    if (row.attribute("content_type") == "game") {
        BuildStore(item, view);
        return;
    }
    SetTitle(item, "msg_your_channel", view);
    SetTexture(item, "/dev_flash/vsh/resource/explore/icon/yourchannels.png", view, true);
    SetSizes(item);
    SetIconUnits(item, 164.0f, 127.0f);
}

using Build = void (*)(paf::PhXmItem&, const Row&, const paf::View&);

const std::map<std::string_view, Build> kBuilders = {
    {"x-user/user", BuildUser},
    {"x-xcb/message", BuildMessage},
    {"x-xcb/person", BuildFriend},
    {"x-xmb/folder-pixmap", BuildFolder},
    {"x-xmb/module-action", BuildDescribed},
    {"x-xmb/xmlhakoniwa", BuildPhotoGallery},
    {"x-xmb/xmlmcutility", BuildFolder},
    {"x-xmb/xmlmessagelist", BuildDescribed},
    {"x-xmb/xmlnpsignup", BuildSignUp},
    {"x-xmb/xmlplus", BuildPlus},
    {"x-xmb/xmlpsp2appdata", BuildUserFolder},   // 0x18DB50
    {"x-xmb/xmlsavedata-ps3", BuildUserFolder},  // 0x193D04
    {"x-xmb/xmlsavedata-psp", BuildUserFolder},  // 0x194E80
    {"x-xmb/xmltrophy", BuildTrophy},
    {"x-xmb/xmlwebbrowser", BuildDescribed},
    {"x-xmb/xmlwelcome", BuildWelcome},
};

// Rows whose title and glass icon are fixed.
constexpr struct {
    std::string_view type;
    const char* title;
    int icon;
} kGlassRows[] = {
    {"x-xmb/xmlbddatamgmt", "msg_bd_data_utility", 0x3F},            // 0x1689B0
    {"x-xmb/xmleditingvideo", "msg_video_editor_and_upload", 0x44},  // 0x172C7C
    {"x-xmb/xmlplaylist", "msg_playlists", 0x26},                    // 0x1895E0
    {"x-xmb/xmlpoweroff", "msg_power_off_console2", 0x37},           // 0x18BC78
    {"x-xmb/xmlpremo", "msg_psp_connection", 0x25},                  // 0x18C3E4
};

}  // namespace

// Textures are never freed, so each is only made once.
std::optional<gfx::TextureId> MakeTexture(const std::string& name, const paf::View& view) {
    static std::map<std::string, std::optional<gfx::TextureId>> made;
    const auto [entry, is_new] = made.try_emplace(name);
    if (!is_new) return entry->second;
    const auto image = [&]() -> std::expected<gfx::Image, std::string> {
        if (!name.starts_with('/')) return view.GetTexture(name);
        const auto file = platform::PathResolver::Current()->Read(name);
        if (!file) return std::unexpected(file.error());
        return paf::ReadPng(*file);
    }();
    if (image) {
        entry->second = paf::CreateTexture(*image);
    } else {
        paf::Log("explore_plugin: {}: {}", name, image.error());
    }
    return entry->second;
}

void SetTexture(paf::PhXmItem& item, const std::string& name, const paf::View& view, bool fade) {
    const auto texture = MakeTexture(name, view);
    if (!texture) return;
    item.SetIcon(*texture);
    if (fade) item.FadeInIcon(kIconFadeMs, paf::FrameClock::Current());
}

void SetTitle(paf::PhXmItem& item, const std::string& name, const paf::View& view) {
    if (const auto text = view.GetString(name)) {
        item.SetText(Text::Title, *text);
    } else {
        paf::Log("explore_plugin: {}", text.error());
    }
}

void SetSizes(paf::PhXmItem& item) {
    const paf::LayoutTable& table = paf::LayoutTable::Current();
    item.SetIconSize({table.Grid(0x10F), table.Grid(0x115), 0.0f});
    item.SetTextX(table.Grid(0x12E));
}

int IconNumber(std::string_view notation) {
    for (const auto& icon : kIcons) {
        if (icon.name == notation) return icon.number;
    }
    return 3;
}

void BuildRow(paf::PhXmItem& item, const Row& row, const paf::View& view) {
    for (const auto& glass : kGlassRows) {
        if (glass.type == row.type) return BuildGlass(item, glass.title, glass.icon, view);
    }
    if (const auto build = kBuilders.find(row.type); build != kBuilders.end()) {
        return build->second(item, row, view);
    }
    paf::Log("explore_plugin: item type {} is not implemented", row.type);
}

}  // namespace explore
