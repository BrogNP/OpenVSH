#include "vsh/keyboard.h"

#include "osk_plugin/interface.h"
#include "paf/controls.h"
#include "paf/view.h"

namespace vsh {
namespace {

constexpr const char* kKeys = "oskfullkeypanel";
constexpr int kPriority = 0x13;
bool g_loading = false;

void Failed() { g_loading = false; }

// One that is still closing opens again by itself.
void LoadKeys() {
    if (g_loading || paf::View::Find(kKeys)) return;
    g_loading = true;
    paf::View::Load({.name = kKeys,
                     .module = "/dev_flash/vsh/module/oskfullkeypanel_plugin.sprx",
                     .resource = "/dev_flash/vsh/resource/oskfullkeypanel_plugin.rco",
                     .priority = kPriority},
                    [](paf::View&) { g_loading = false; }, Failed);
}

}  // namespace

void LoadKeyboard() {
    const paf::PhEditBox* const box = paf::PhEditBox::Editing();
    if (g_loading || !box) return;
    if (box->title().empty() || paf::View::Find(osk_plugin::kView)) return LoadKeys();
    // 0xD2658. The window comes first, so that the keys are on top of it.
    g_loading = true;
    paf::View::Load({.name = osk_plugin::kView,
                     .module = "/dev_flash/vsh/module/osk_plugin.sprx",
                     .resource = "/dev_flash/vsh/resource/osk_plugin.rco",
                     .priority = kPriority},
                    [](paf::View&) {
                        g_loading = false;
                        LoadKeys();
                    },
                    Failed);
}

}  // namespace vsh
