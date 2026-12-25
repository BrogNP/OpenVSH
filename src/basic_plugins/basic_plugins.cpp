// basic_plugins.sprx: system_plugin, msgdialog_plugin and impose_plugin share
// it. Only system_plugin exists, and only its clock, its hint bar and what the
// background and the sounds need of it.
#include "basic_plugins/busy.h"
#include "basic_plugins/interface.h"
#include "basic_plugins/navi.h"
#include "custom_render_plugin/interface.h"
#include "xuser/users.h"

namespace {

// 0x6DB4. The firmware also shows or hides two widgets of its own here.
void ShowBackground(float ms, bool show) { custom_render::FadeBackground(ms, show); }

// 0x88F4, which hands the settings to 0x9340.
void LoadTheme() {
    const auto* const users = xuser::Users::Current();
    const auto colour = users ? users->GetInt(0, xuser::Id::Colour).value_or(0) : 0;
    custom_render::SetColour(colour <= 12 ? static_cast<int>(colour) : 0);
}

basic_plugins::Colour g_colour{0.32f, 0.36f, 0.37f, 1.0f};  // 0x4FDFC, set at 0x47A0

basic_plugins::SystemInterface g_system{
    .colour = [] { return g_colour; },
    .set_colour = [](const basic_plugins::Colour& colour) { g_colour = colour; },
    .show_background = ShowBackground,
    .load_theme = LoadTheme,
    .show_clock = basic_plugins::busy::ShowClock,
    .show_hint = basic_plugins::navi::Show,
    .set_hint_text = basic_plugins::navi::SetText};

void Init(paf::View* view) { view->SetInterface(basic_plugins::kSystemInterface, &g_system); }

// 0x44A8. 0x6ED4 sets the other default sounds too, which nothing here uses yet.
void Start(paf::View* view) {
    basic_plugins::busy::Open(*view);
    basic_plugins::navi::Open(*view);
    using enum paf::DefaultSound;
    paf::View::SetDefaultSound(ControlPush, view->name(), "snd_decide");
    paf::View::SetDefaultSound(ControlMove, view->name(), "snd_cursor");
    paf::View::SetDefaultSound(CategoryMove, view->name(), "snd_cursor");
    paf::View::SetDefaultSound(ListPush, view->name(), "snd_decide");
    paf::View::SetDefaultSound(MenuPush, view->name(), "snd_decide");
    paf::View::SetDefaultSound(MenuMove, view->name(), "snd_cursor");
}

paf::ViewCallbacks g_system_callbacks{
    .init = Init, .start = Start, .unknown2 = nullptr, .stop = nullptr};

}  // namespace

PRX_EXPORT int module_start(std::size_t, void* argp) {
    (*static_cast<paf::Module**>(argp))
        ->SetInterface(basic_plugins::kSystemCallbacks, &g_system_callbacks);
    return 0;
}

PRX_EXPORT int module_stop() { return 0; }
