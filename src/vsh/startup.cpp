#include "vsh/startup.h"

#include "basic_plugins/interface.h"
#include "custom_render_plugin/interface.h"
#include "paf/log.h"
#include "xmb_plugin/interface.h"

#include <functional>
#include <utility>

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
    const auto load = [this](const char* name, const char* module, const char* resource,
                             int callbacks = 1, std::function<void(paf::View&)> loaded = {},
                             int priority = 100) {
        views_.Load({.name = name,
                     .module = std::string("/dev_flash/vsh/module/") + module,
                     .resource = std::string("/dev_flash/vsh/resource/") + resource,
                     .callbacks_interface = callbacks,
                     .priority = priority},
                    [loaded = std::move(loaded)](paf::View& view) {
                        paf::Log("view {} loaded", view.name());
                        if (loaded) loaded(view);
                    });
    };
    load("system_plugin", "basic_plugins.sprx", "system_plugin.rco",
         basic_plugins::kSystemCallbacks);
    load("custom_render_plugin", "custom_render_plugin.sprx", "custom_render_plugin.rco", 1,
         [this](paf::View& view) {
             // 0xCD758. A console that has been set up starts booting at once, while
             // the rest still loads.
             if (!boot_sequence_done_) StartBootSequence(view);
         });
    load("msgdialog_plugin", "basic_plugins.sprx", "msgdialog_plugin.rco",
         basic_plugins::kMsgDialogCallbacks);
    load("impose_plugin", "basic_plugins.sprx", "impose_plugin.rco",
         basic_plugins::kImposeCallbacks, {}, 7);
    load("soundvisualizer_plugin", "soundvisualizer_plugin.sprx", "soundvisualizer_plugin.rco");
    load("xmb_plugin", "xmb_plugin.sprx", "xmb_plugin_normal.rco", 1, {}, 0x32);

    base_plugins_pending_ = true;
    jobs_.Start({}, [this] {
        base_plugins_pending_ = false;
        TryGate();
    });
}

void Startup::StartBootSequence(paf::View& render) {
    const auto* const interface = static_cast<const custom_render::Interface*>(
        render.GetInterface(custom_render::kInterface));
    basic_plugins::ShowBackground(0.0f, true);
    boot_sequence_running_ = true;
    render.SetListener([this](int message) {
        if (message == 0) OnBootSequenceDone();
    });
    if (!interface || !interface->start_cold_boot()) {
        paf::Log("startup: the boot sequence cannot play");
        OnBootSequenceDone();
    }
}

void Startup::OnBootSequenceDone() {
    boot_sequence_running_ = false;
    boot_sequence_done_ = true;
    TryGate();
}

void Startup::TryGate() {
    if (startup_job_pending_ || base_plugins_pending_ || boot_sequence_running_) return;
    HandOff();
}

void Startup::HandOff() {
    // The firmware first checks for conditions that need their own screen, such as
    // first-time setup. None of those exist yet.
    paf::View* const render = paf::View::Find("custom_render_plugin");
    if (!boot_sequence_done_ && render) {
        StartBootSequence(*render);
        return;
    }
    ShowXmb();
}

void Startup::ShowXmb() {
    paf::View* const view = paf::View::Find("xmb_plugin");
    const auto* xmb =
        view ? static_cast<const xmb::Interface*>(view->GetInterface(xmb::kInterface)) : nullptr;
    if (!xmb) {
        // The firmware returns silently here.
        paf::Log("startup: xmb_plugin has no XMB2 interface, so there is no XMB to show");
        phase_ = Phase::XmbMissing;
        return;
    }
    xmb->command(xmb::kShow);
    basic_plugins::ShowBackground(500.0f, true);
    phase_ = Phase::XmbShown;
}

}  // namespace vsh
