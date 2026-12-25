#include "sysconf_plugin/theme_config.h"

#include "basic_plugins/interface.h"
#include "custom_render_plugin/interface.h"
#include "paf/layout_table.h"
#include "paf/log.h"
#include "paf/menu_list.h"
#include "sysconf_plugin/setting_page.h"
#include "vsh/option_menu.h"
#include "xuser/users.h"

#include <array>
#include <optional>
#include <string>

namespace sysconf {
namespace {

constexpr int kSlot = 7;  // in category_setting_plugin
constexpr const char* kPage = "page_theme_config";
constexpr const char* kList = "xlist_theme_config";

std::uint32_t UserSetting(xuser::Id id) {
    const auto* const users = xuser::Users::Current();
    return users ? users->GetInt(0, id).value_or(0) : 0;
}

// Above 12 it counts as the original.
int SavedColour() {
    const std::uint32_t colour = UserSetting(xuser::Id::Colour);
    return colour <= 12 ? static_cast<int>(colour) : 0;
}

// What a row says its value is: a text of the resource, or null for none.
// No theme can be installed yet.
const char* ThemeValue() { return "msg_theme_default"; }
// 0x12664. A chosen colour has no name.
const char* ColourValue() { return SavedColour() == 0 ? "msg_theme_default" : nullptr; }
const char* BackgroundValue() {
    switch (UserSetting(xuser::Id::Wallpaper)) {
        case 1: return "msg_theme_classic";
        case 2: return "msg_wallpaper";
        default: return "msg_theme_default";
    }
}
// 0x155F88, for the languages with Latin letters.
const char* FontValue() {
    switch (UserSetting(xuser::Id::Font)) {
        case 3: return "msg_font_01";
        case 4: return "msg_font_02";
        default: return "msg_theme_default";
    }
}

struct Row {
    const char* title;
    const char* explanation;
    const char* (*value)();
};
constexpr Row kRows[] = {  // 0xB99C
    {"msg_theme", "msg_theme_explanation", ThemeValue},
    {"msg_color", "msg_color_explanation", ColourValue},
    {"msg_background", "msg_background_explanation", BackgroundValue},
    {"msg_font", "msg_font_explanation", FontValue},
};
constexpr int kRowCount = static_cast<int>(std::size(kRows));
constexpr int kColourRow = 1;

std::u16string Value(const paf::View& view, const Row& row) {
    const char* const name = row.value();
    if (!name) return {};
    const auto text = view.GetString(name);
    if (!text) paf::Log("sysconf_plugin: {}", text.error());
    return text.value_or(u"");
}

paf::PhXmList& List(const paf::EventArgs& args) {
    return static_cast<paf::PhXmList&>(*args.widget);
}
paf::PhXmList* ThemeList(const paf::View& view) {
    return dynamic_cast<paf::PhXmList*>(view.FindWidget(kList));
}

// 0xB6A0.
void OnInitList(paf::View* view, const paf::EventArgs& args) {
    paf::PhXmList& list = List(args);
    SetUpList(*view, list, kRowCount, RememberedRow(kSlot));
    SetExplanation(*view, list, kRows[list.current()].explanation);
}

// 0xAFDC.
void OnScrollIn(paf::View* view, const paf::EventArgs& args) {
    paf::PhXmItem* const item = List(args).item(args.index);
    const Row& row = kRows[args.index];
    const auto title = view->GetString(row.title);
    if (!title) paf::Log("sysconf_plugin: {}", title.error());
    if (item && title) SetRow(*item, *title, Value(*view, row));
}

// 0xB784.
void OnActivateMenu(paf::View* view, const paf::EventArgs&) {
    if (paf::PhXmList* const list = ThemeList(*view)) ActivateList(*list);
}

// 0xBE4C.
void OnCursorMove(paf::View* view, const paf::EventArgs& args) {
    SetExplanation(*view, List(args), kRows[args.index].explanation, args.before);
    StepEffect(args.index, args.before);
}

// 0xBDA4.
void OnCancelMenu(paf::View*, const paf::EventArgs& args) {
    if (!args.repeat) Close(List(args), kSlot);
}

// Choosing a colour, in the panel at the side. The page for it holds planes for
// several menus, and the firmware fills in the one it needs.
constexpr const char* kColourPage = "page_optionmenu";
constexpr const char* kColourPlane = "plane_menu0_center";
constexpr const char* kColourMenu = "plane_menu0_center_LowerMenu";
constexpr std::uint32_t kColourX = 0x47B;
constexpr std::uint32_t kSwatchSize = 0x468;
constexpr int kPreviewTimer = 0x18;
constexpr float kPreviewMs = 500.0f;

constexpr std::array<std::array<float, 3>, 12> kSwatches{{
    {0.725f, 0.750f, 0.796f}, {0.800f, 0.722f, 0.110f}, {0.451f, 0.663f, 0.157f},
    {0.871f, 0.435f, 0.506f}, {0.114f, 0.486f, 0.114f}, {0.576f, 0.439f, 0.745f},
    {0.145f, 0.725f, 0.671f}, {0.035f, 0.216f, 0.651f}, {0.553f, 0.208f, 0.608f},
    {0.765f, 0.565f, 0.067f}, {0.396f, 0.263f, 0.094f}, {0.722f, 0.208f, 0.145f},
}};

// 0x11F50.
void OpenColours(paf::View& view, paf::PhXmList& list) {
    if (!vsh::OptionMenu::Open(view, kColourPage, kColourX, kColourPlane)) return;
    DimList(list);
    auto* const menu = dynamic_cast<paf::PhMenuList*>(view.FindWidget(kColourMenu));
    if (!menu) return;
    const auto original = view.GetString("msg_theme_default");
    if (!original) paf::Log("sysconf_plugin: {}", original.error());
    menu->AddItem(original.value_or(u""));
    const float size = paf::LayoutTable::Current().Grid(kSwatchSize);
    for (const auto& swatch : kSwatches) {
        menu->AddItem(u"\u25A0", {.colour = swatch, .text_size = size});
    }
    menu->SetSelected(SavedColour());
}

void CloseColours(paf::View& view, paf::PhXmList& list) {
    list.ClearTimer(kPreviewTimer);
    CloseOptions(view, list, kColourPage, kPage);
}

// Shows a colour once the cursor has rested on it.
void OnMenuCursorMove(paf::View* view, const paf::EventArgs& args) {
    if (paf::PhXmList* const list = ThemeList(*view)) {
        list->SetTimer(kPreviewTimer, kPreviewMs,
                       [colour = args.index] { custom_render::SetColour(colour); });
    }
}

// 0x135E0.
void OnMenuPush(paf::View* view, const paf::EventArgs& args) {
    paf::PhXmList* const list = ThemeList(*view);
    if (!list) return;
    basic_plugins::PlaySound("snd_decide");
    custom_render::SetColour(args.index);
    CloseColours(*view, *list);
    if (args.index == SavedColour()) return;
    xuser::Users* const users = xuser::Users::Current();
    if (!users ||
        !users->SetInt(0, xuser::Id::Colour, static_cast<std::uint32_t>(args.index))) {
        paf::Log("sysconf_plugin: the colour cannot be kept");
    }
    if (paf::PhXmItem* const item = list->item(kColourRow)) {
        SetValue(*item, Value(*view, kRows[kColourRow]));
    }
}

// 0x12474.
void OnMenuCancel(paf::View* view, const paf::EventArgs& args) {
    paf::PhXmList* const list = ThemeList(*view);
    if (args.repeat || !list) return;
    CloseColours(*view, *list);
    basic_plugins::PlaySound("snd_cancel");
    custom_render::SetColour(SavedColour());
}

// 0xBB78. Only the colour can be chosen so far.
void OnPush(paf::View* view, const paf::EventArgs& args) {
    if (args.repeat) return;
    if (args.index == kColourRow) {
        OpenColours(*view, List(args));
    } else {
        paf::Log("sysconf_plugin: {} cannot be changed yet", kRows[args.index].title);
    }
}

void Nothing(paf::View*, const paf::EventArgs&) {}

constexpr paf::ViewEvent kEvents[] = {
    {"OnInitMenuThemeConfig", Nothing},  // makes the rows
    {"OnInitXmListThemeConfig", OnInitList},
    {"OnScrollInXmListThemeConfig", OnScrollIn},
    {"OnActivateMenuThemeConfig", OnActivateMenu},
    {"OnCursorMoveXmListThemeConfig", OnCursorMove},
    {"OnPushXmListThemeConfig", OnPush},
    {"OnCancelMenuThemeConfig", OnCancelMenu},
    {"Menu::cbPush", OnMenuPush},
    {"Menu::cbCursorMove", OnMenuCursorMove},
    {"Menu::cbCancel", OnMenuCancel},
};

}  // namespace

std::span<const paf::ViewEvent> ThemeConfigEvents() { return kEvents; }

}  // namespace sysconf
