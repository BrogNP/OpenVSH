#include "test_plugin.h"

#include "paf/export.h"
#include "paf/view.h"

namespace {

int g_init = 0;
int g_start = 0;
TestInterface g_interface{[] { return g_init; }, [] { return g_start; }, nullptr};

paf::ViewCallbacks g_callbacks{
    .init = [](paf::View* view) {
        ++g_init;
        view->SetInterface(kTestInterface, &g_interface);
    },
    .start = [](paf::View*) { ++g_start; },
    .unknown2 = nullptr,
    .stop = [](paf::View*) {
        if (g_interface.stop_calls) ++*g_interface.stop_calls;
    },
};

}  // namespace

PRX_EXPORT int module_start(std::size_t, void* argp) {
    (*static_cast<paf::Module**>(argp))->SetInterface(1, &g_callbacks);
    return 0;
}

PRX_EXPORT int module_stop() { return 0; }
