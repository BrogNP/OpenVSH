// sysconf_plugin.sprx: the submenus of Settings. Only Theme Settings and Sound
// Settings exist so far.
#include "paf/export.h"
#include "paf/log.h"
#include "paf/module.h"
#include "paf/view.h"
#include "sysconf_plugin/interface.h"
#include "sysconf_plugin/sound_config.h"
#include "sysconf_plugin/theme_config.h"
#include "xmb_plugin/interface.h"

#include <vector>

namespace {

paf::View* g_view = nullptr;
std::vector<paf::ViewEvent> g_events;  // of every page

// 0xCF228. The pages that exist.
const char* PageName(int page) {
    switch (page) {
        case 5: return "page_theme_config";
        case 9: return "page_sound_config";
        default: return nullptr;
    }
}

// 0xCEA88. The firmware opens page_main first, whose only part here is this.
bool Open(int page) {
    const char* const name = PageName(page);
    const auto* const shell = xmb::Get<xmb::Interface>(xmb::kInterface);
    const auto* const modules = xmb::Get<xmb::ModuleInterface>(xmb::kModuleInterface);
    if (!name || !shell || !modules) {
        paf::Log("sysconf_plugin: settings page {} is not implemented", page);
        if (modules) modules->unload(xmb::kSysconf);
        return false;
    }
    shell->set_state(1, xmb::kDepth);
    return g_view->PageOpen(name);
}

sysconf::Interface g_interface{.open = Open};

paf::ViewCallbacks g_callbacks{
    .init = [](paf::View* view) {
        g_view = view;
        view->SetInterface(sysconf::kInterface, &g_interface);
        g_events.clear();
        for (const auto events : {sysconf::SoundConfigEvents(), sysconf::ThemeConfigEvents()}) {
            g_events.insert(g_events.end(), events.begin(), events.end());
        }
        view->SetEvents(g_events);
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
