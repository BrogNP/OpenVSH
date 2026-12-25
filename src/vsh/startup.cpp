#include "vsh/startup.h"

#include "basic_plugins/interface.h"
#include "custom_render_plugin/interface.h"
#include "paf/key_repeat.h"
#include "paf/log.h"
#include "vsh/login.h"
#include "xmb_plugin/interface.h"
#include "xuser/users.h"

#include <chrono>
#include <functional>
#include <thread>
#include <utility>

namespace vsh {

namespace {

Startup* g_startup = nullptr;

const xmb::Interface* Xmb() { return xmb::Get<xmb::Interface>(xmb::kInterface); }

}  // namespace

void Login(std::uint32_t user) {
    if (g_startup) g_startup->Login(user);
}

Startup::~Startup() {
    if (g_startup == this) g_startup = nullptr;
}

void Startup::Begin() {
    g_startup = this;
    // 0xD503C sets up fonts, codecs and network services here. None of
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
    LoadXmb();

    base_plugins_pending_ = true;
    jobs_.Start({}, [this] {
        base_plugins_pending_ = false;
        TryGate();
    });
}

void Startup::LoadXmb(std::function<void(paf::View&)> loaded) {
    views_.Load({.name = "xmb_plugin",
                 .module = "/dev_flash/vsh/module/xmb_plugin.sprx",
                 .resource = "/dev_flash/vsh/resource/xmb_plugin_normal.rco",
                 .priority = 0x32},
                [loaded = std::move(loaded)](paf::View& view) {
                    paf::Log("view {} loaded", view.name());
                    if (loaded) loaded(view);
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

// 0xCD85C makes the first user, so there always is one.
void Startup::LoginUser() {
    xuser::Users* const users = xuser::Users::Current();
    if (!users || users->logged_in() != 0) return;
    if (users->list().empty()) {
        const auto made =
            users->Create("User", "/dev_flash/vsh/resource/explore/user/000.png");
        if (!made) paf::Log("startup: no user: {}", made.error());
    }
    if (const std::uint32_t id = users->LoginAtStart()) {
        users->Login(id);
    } else {
        paf::Log("startup: nobody is logged in");
    }
}

void Startup::ShowXmb() {
    const auto* const xmb = Xmb();
    if (!xmb) {
        // The firmware returns silently here.
        paf::Log("startup: xmb_plugin has no XMB2 interface, so there is no XMB to show");
        phase_ = Phase::XmbMissing;
        return;
    }
    if (phase_ == Phase::Loading) LoginUser();
    xmb->command(xmb::kShow);
    basic_plugins::LoadTheme();
    basic_plugins::ShowBackground(500.0f, true);
    phase_ = Phase::XmbShown;
}

void Startup::Login(std::uint32_t user) {
    if (login_running_) return;
    login_running_ = true;
    if (paf::KeyRepeat* const keys = paf::KeyRepeat::Current()) keys->Lock();
    if (const auto* const xmb = Xmb()) xmb->set_state(0, xmb::kVisibility | xmb::kLogin);
    jobs_.Start([] { std::this_thread::sleep_for(std::chrono::milliseconds(200)); },
                [this, user] { FinishLogin(user); });
}

void Startup::FinishLogin(std::uint32_t user) {
    for (const char* const view :
         {"user_plugin", "category_setting_plugin", "explore_plugin", "xmb_plugin"}) {
        views_.Unload(view);
    }
    if (xuser::Users* const users = xuser::Users::Current()) {
        users->Logout();
        if (user != 0 && !users->Login(user)) paf::Log("login: there is no user {}", user);
    }
    LoadXmb([this](paf::View&) {
        ShowXmb();
        login_running_ = false;
        if (paf::KeyRepeat* const keys = paf::KeyRepeat::Current()) keys->Unlock();
    });
}

}  // namespace vsh
