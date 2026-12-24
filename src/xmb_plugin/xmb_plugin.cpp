// xmb_plugin.sprx: owns the XMB page. Only the category bar exists so far.
#include "paf/export.h"
#include "paf/log.h"
#include "paf/view.h"
#include "paf/xm_bar.h"
#include "vsh/startup.h"

namespace {

paf::View* g_view = nullptr;

// xmb_plugin: 0x4BD8.
void Show(int mode) {
    if (!g_view || (mode != 0x10 && mode != 0x11)) {
        paf::Log("xmb_plugin: show mode {:#x} is not implemented", mode);
        return;
    }
    if (!g_view->PageOpen("page_xmb")) return;
    auto* bar = dynamic_cast<paf::PhXmBar*>(g_view->FindWidget("xmenu"));
    if (!bar) return;
    bar->on_cursor_move = [bar](int now, int before) {
        paf::Log("xmb_plugin: {} -> {}", bar->list_name(before), bar->list_name(now));
    };
    // The firmware then jumps to a starting category (0x6A8C). How it chooses
    // one is not traced, so this stays on the first.
    bar->SetFocus();
}

vsh::XmbInterface g_xmb{.show = Show};

paf::ViewCallbacks g_callbacks{
    .init = [](paf::View* view) {
        g_view = view;
        view->SetInterface(vsh::kXmbInterface, &g_xmb);
    },
    .start = nullptr,
    .unknown2 = nullptr,
    .stop = [](paf::View*) { g_view = nullptr; },
};

}  // namespace

PRX_EXPORT int module_start(std::size_t, void* argp) {
    (*static_cast<paf::Module**>(argp))->SetInterface(1, &g_callbacks);
    return 0;
}

PRX_EXPORT int module_stop() { return 0; }
