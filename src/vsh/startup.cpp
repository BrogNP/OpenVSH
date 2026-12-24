#include "vsh/startup.h"

#include "paf/log.h"

namespace vsh {

void Startup::Begin() {
    // 0xD503C sets up fonts, codecs, users and network services here. None of
    // those exist yet, so the job only holds its place in the order.
    startup_job_pending_ = true;
    jobs_.Start({}, [this] {
        startup_job_pending_ = false;
        TryGate();
    });
    LoadBasePlugins();
}

void Startup::LoadBasePlugins() {
    const auto load = [this](const char* name, const char* module, const char* resource) {
        views_.Load({.name = name,
                     .module = std::string("/dev_flash/vsh/module/") + module,
                     .resource = std::string("/dev_flash/vsh/resource/") + resource},
                    [](paf::View& view) { paf::Log("view {} loaded", view.name()); });
    };
    load("system_plugin", "basic_plugins.sprx", "system_plugin.rco");
    load("custom_render_plugin", "custom_render_plugin.sprx", "custom_render_plugin.rco");
    load("msgdialog_plugin", "basic_plugins.sprx", "msgdialog_plugin.rco");
    load("impose_plugin", "basic_plugins.sprx", "impose_plugin.rco");
    load("soundvisualizer_plugin", "soundvisualizer_plugin.sprx", "soundvisualizer_plugin.rco");
    load("xmb_plugin", "xmb_plugin.sprx", "xmb_plugin_normal.rco");

    base_plugins_pending_ = true;
    jobs_.Start({}, [this] {
        base_plugins_pending_ = false;
        TryGate();
    });
}

void Startup::TryGate() {
    if (startup_job_pending_ || base_plugins_pending_) return;
    HandOff();
}

void Startup::HandOff() {
    // The firmware first checks for conditions that need their own screen, then
    // runs the cold boot sequence in custom_render_plugin (0xCD628) and comes
    // back here when it ends. Neither exists yet.
    paf::Log("startup: first-time checks and the cold boot sequence are not implemented");
    ShowXmb();
}

void Startup::ShowXmb() {
    paf::View* const view = paf::View::Find("xmb_plugin");
    const auto* xmb =
        view ? static_cast<const XmbInterface*>(view->GetInterface(kXmbInterface)) : nullptr;
    if (!xmb) {
        // The firmware returns silently here.
        paf::Log("startup: xmb_plugin has no XMB2 interface, so there is no XMB to show");
        phase_ = Phase::XmbMissing;
        return;
    }
    xmb->show(0x10);
    phase_ = Phase::XmbShown;
}

}  // namespace vsh
