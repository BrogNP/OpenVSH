#include "sysconf_plugin/sound_config.h"

#include "basic_plugins/interface.h"
#include "paf/log.h"
#include "paf/menu_list.h"
#include "paf/sound.h"
#include "sysconf_plugin/setting_page.h"
#include "xsetting/settings.h"

#include <vector>

namespace sysconf {
namespace {

constexpr int kSlot = 0xC;  // in category_setting_plugin
constexpr const char* kPage = "page_sound_config";

struct Row {
    const char* title;
    const char* options;  // the page that offers its values, or null
    const char* explanation;
    std::size_t (*choice)(const xsetting::Settings& settings);  // the present value
    void (*choose)(xsetting::Settings& settings, std::size_t choice);
};

// 0xC14AC. The console asks the audio output, which takes it from this setting.
std::size_t MultiOutput(const xsetting::Settings& settings) {
    return settings.GetInt(xsetting::Id::AudioMultiOutput).value_or(0) == 1;
}
// 0xC184C. The console then sets up its connectors, and explains them in a dialog
// when this was turned on. Neither exists here.
void SetMultiOutput(xsetting::Settings& settings, std::size_t choice) {
    settings.SetInt(xsetting::Id::AudioMultiOutput, static_cast<std::uint32_t>(choice));
}
// 0xBDC7C.
std::size_t KeyTone(const xsetting::Settings& settings) { return settings.SoundEffect(); }
// 0xC1404.
void SetKeyTone(xsetting::Settings& settings, std::size_t choice) {
    const bool on = choice == 1;
    if (on == settings.SoundEffect()) return;
    if (paf::SoundOutput* const output = paf::SoundOutput::Current()) output->Enable(on);
    settings.SetSoundEffect(on);
}

constexpr Row kRows[] = {
    {"msg_sound_output_setting", nullptr, "msg_sound_output_setting_explanation", nullptr,
     nullptr},
    {"msg_audio_multi_output", "page_sound_config_multi_output",
     "msg_audio_multi_output_explanation", MultiOutput, SetMultiOutput},
    {"msg_sound_key", "page_sound_config_operation_sound", "msg_sound_key_explanation", KeyTone,
     SetKeyTone},
};

std::vector<const Row*> g_rows;

paf::PhXmList& List(const paf::EventArgs& args) {
    return static_cast<paf::PhXmList&>(*args.widget);
}

// 0xC16A4. The second row is left out while no audio output is selected, which
// cannot happen here, and remote play hides the first two.
void OnInitMenu(paf::View*, const paf::EventArgs&) {
    g_rows.clear();
    for (const Row& row : kRows) g_rows.push_back(&row);
}

// 0xBFA28.
void OnInitList(paf::View* view, const paf::EventArgs& args) {
    paf::PhXmList& list = List(args);
    SetUpList(*view, list, static_cast<int>(g_rows.size()), RememberedRow(kSlot));
    SetExplanation(*view, list, g_rows[list.current()]->explanation);
}

// 0xC51A4.
void OnScrollIn(paf::View* view, const paf::EventArgs& args) {
    paf::PhXmItem* const item = List(args).item(args.index);
    const Row& row = *g_rows[args.index];
    const auto title = view->GetString(row.title);
    if (!title) paf::Log("sysconf_plugin: {}", title.error());
    if (!item || !title) return;
    const auto* const settings = xsetting::Settings::Current();
    SetRow(*item, *title,
           row.options && settings
               ? OptionText(*view, row.options, row.choice(*settings))
               : std::nullopt);
}

// 0xC154C.
void OnActivateMenu(paf::View* view, const paf::EventArgs&) {
    if (paf::PhWidget* const list = view->FindWidget("xlist_sound_config")) {
        ActivateList(static_cast<paf::PhXmList&>(*list));
    }
}

// 0xC5DD8.
void OnCursorMove(paf::View* view, const paf::EventArgs& args) {
    SetExplanation(*view, List(args), g_rows[args.index]->explanation, args.before);
    StepEffect(args.index, args.before);
}

paf::PhXmList* SettingList(const paf::View& view) {
    return dynamic_cast<paf::PhXmList*>(view.FindWidget("xlist_sound_config"));
}

// 0xC4D8C. The first row opens a wizard, which does not exist yet.
void OnPush(paf::View* view, const paf::EventArgs& args) {
    if (args.repeat) return;
    const Row& row = *g_rows[args.index];
    if (row.options) {
        OpenOptions(*view, List(args), row.options);
    } else {
        paf::Log("sysconf_plugin: {} cannot be changed yet", row.title);
    }
}

// 0xC59A4.
void OnInitOptions(paf::View* view, const paf::EventArgs& args) {
    auto* const menu = dynamic_cast<paf::PhMenuList*>(args.widget);
    const paf::PhXmList* const list = SettingList(*view);
    const auto* const settings = xsetting::Settings::Current();
    if (!menu || !list || !settings) return;
    if (const Row& row = *g_rows[list->current()]; row.choice) {
        menu->SetSelected(static_cast<int>(row.choice(*settings)));
    }
}

// 0xC5A78.
void OnPushOption(paf::View* view, const paf::EventArgs& args) {
    basic_plugins::PlaySound("snd_decide");
    paf::PhXmList* const list = SettingList(*view);
    auto* const settings = xsetting::Settings::Current();
    if (!list) return;
    const Row& row = *g_rows[list->current()];
    if (!row.options) return;
    if (settings) {
        row.choose(*settings, static_cast<std::size_t>(args.index));
        paf::PhXmItem* const item = list->item(list->current());
        const auto value = OptionText(*view, row.options, row.choice(*settings));
        if (item && value) SetValue(*item, *value);
    }
    CloseOptions(*view, *list, row.options, kPage);
}

// 0xC4508.
void OnCancelOptions(paf::View* view, const paf::EventArgs& args) {
    if (args.repeat) return;
    basic_plugins::PlaySound("snd_cancel");
    paf::PhXmList* const list = SettingList(*view);
    if (!list) return;
    if (const char* const options = g_rows[list->current()]->options) {
        CloseOptions(*view, *list, options, kPage);
    }
}

// 0xC4318.
void OnCancelMenu(paf::View*, const paf::EventArgs& args) {
    if (!args.repeat) Close(List(args), kSlot);
}

constexpr paf::ViewEvent kEvents[] = {
    {"OnInitMenuSoundConfig", OnInitMenu},
    {"OnInitXmListSoundConfig", OnInitList},
    {"OnScrollInXmListSoundConfig", OnScrollIn},
    {"OnActivateMenuSoundConfig", OnActivateMenu},
    {"OnCursorMoveXmListSoundConfig", OnCursorMove},
    {"OnPushXmListSoundConfig", OnPush},
    {"OnCancelMenuSoundConfig", OnCancelMenu},
    {"OnInitMlistSoundConfig", OnInitOptions},
    {"OnPushMlistSoundConfig", OnPushOption},
    {"OnCancelPageSoundConfig", OnCancelOptions},
};

}  // namespace

std::span<const paf::ViewEvent> SoundConfigEvents() { return kEvents; }

}  // namespace sysconf
