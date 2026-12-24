// xmb_plugin.sprx: owns the XMB page. Only the category bar exists so far.
#include "custom_render_plugin/interface.h"
#include "paf/export.h"
#include "paf/log.h"
#include "paf/view.h"
#include "paf/xm_bar.h"
#include "vsh/startup.h"

#include <algorithm>
#include <iterator>

namespace {

paf::View* g_view = nullptr;

// Icon numbers in list order. Table 0x1A0F8, used by 0x6F6C. PSN has none: its
// icon is the bitmap tex_psn, which nothing can draw yet.
constexpr int kIcons[] = {1, 2, 3, 4, 5, 35, 6, 7, 0, 8};

void SetIcons(paf::PhXmBar& bar) {
    const paf::View* const view = paf::View::Find("custom_render_plugin");
    const auto* render = view ? static_cast<const custom_render::Interface*>(
                                    view->GetInterface(custom_render::kInterface))
                              : nullptr;
    if (!render) {
        paf::Log("xmb_plugin: custom_render_plugin is not available, so there are no icons");
        return;
    }
    for (int i = 0; i < std::min(bar.count(), static_cast<int>(std::size(kIcons))); ++i) {
        if (kIcons[i] == 0 || !render->set_icon(bar, i, kIcons[i])) {
            paf::Log("xmb_plugin: no icon for {}", bar.list_name(i));
        }
    }
}

// xmb_plugin: 0x4BD8.
void Show(int mode) {
    if (!g_view || (mode != 0x10 && mode != 0x11)) {
        paf::Log("xmb_plugin: show mode {:#x} is not implemented", mode);
        return;
    }
    if (!g_view->PageOpen("page_xmb")) return;
    auto* bar = dynamic_cast<paf::PhXmBar*>(g_view->FindWidget("xmenu"));
    if (!bar) return;
    SetIcons(*bar);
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
