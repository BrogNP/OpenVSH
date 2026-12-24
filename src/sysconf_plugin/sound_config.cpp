#include "sysconf_plugin/sound_config.h"

#include "paf/log.h"
#include "sysconf_plugin/setting_page.h"

#include <vector>

namespace sysconf {
namespace {

constexpr int kSlot = 0xC;  // in category_setting_plugin

struct Row {
    const char* title;
    const char* options;  // the page that offers its values, or null
    const char* explanation;
    std::size_t choice;  // the present value
};

// The console reads the present values through vshmain. That is not connected to
// anything yet, so these are fixed: one output at a time, and menu sounds on.
constexpr Row kRows[] = {
    {"msg_sound_output_setting", nullptr, "msg_sound_output_setting_explanation", 0},
    {"msg_audio_multi_output", "page_sound_config_multi_output",
     "msg_audio_multi_output_explanation", 0},
    {"msg_sound_key", "page_sound_config_operation_sound", "msg_sound_key_explanation", 1},
};

std::vector<const Row*> g_rows;

paf::PhXmList& List(const paf::EventArgs& args) {
    return static_cast<paf::PhXmList&>(*args.widget);
}

// 0xC16A4. The second row is left out if the hardware lacks the feature, and
// remote play hides the first two.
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
    SetRow(*item, *title,
           row.options ? OptionText(*view, row.options, row.choice) : std::nullopt);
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

// 0xC4D8C opens the row's options, which do not exist yet.
void OnPush(paf::View*, const paf::EventArgs& args) {
    if (!args.repeat) paf::Log("sysconf_plugin: {} cannot be changed yet", g_rows[args.index]->title);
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
};

}  // namespace

std::span<const paf::ViewEvent> SoundConfigEvents() { return kEvents; }

}  // namespace sysconf
