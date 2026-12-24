// basic_plugins.sprx: system_plugin, msgdialog_plugin and impose_plugin share
// it. Only system_plugin exists, and only what the background needs of it.
#include "basic_plugins/interface.h"
#include "custom_render_plugin/interface.h"

namespace {

// 0x6DB4. The firmware also shows or hides two widgets of its own here.
void ShowBackground(float ms, bool show) { custom_render::FadeBackground(ms, show); }

basic_plugins::SystemInterface g_system{.show_background = ShowBackground};

void Init(paf::View* view) { view->SetInterface(basic_plugins::kSystemInterface, &g_system); }

paf::ViewCallbacks g_system_callbacks{
    .init = Init, .start = nullptr, .unknown2 = nullptr, .stop = nullptr};

}  // namespace

PRX_EXPORT int module_start(std::size_t, void* argp) {
    (*static_cast<paf::Module**>(argp))
        ->SetInterface(basic_plugins::kSystemCallbacks, &g_system_callbacks);
    return 0;
}

PRX_EXPORT int module_stop() { return 0; }
