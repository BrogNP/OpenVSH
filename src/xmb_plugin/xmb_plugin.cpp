// xmb_plugin.sprx: owns the XMB pages, with the category bar and the status strip.
// explore_plugin and category_setting_plugin fill it.
#include "category_setting_plugin/interface.h"
#include "custom_render_plugin/interface.h"
#include "explore_plugin/interface.h"
#include "gfx/renderer.h"
#include "paf/export.h"
#include "paf/font.h"
#include "paf/log.h"
#include "paf/timer.h"
#include "paf/view.h"
#include "paf/xm_bar.h"
#include "xmb_plugin/indicator.h"
#include "xmb_plugin/interface.h"

#include <algorithm>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace {

paf::View* g_view = nullptr;

constexpr float kFadeMs = 200.0f;  // 0x17FD8
constexpr float kMoveMs = 200.0f;  // +0x520, set from 0x17FBC

unsigned g_state = 0;  // +0x524

// In category order. Names 0x1A814, icon numbers 0x1A0F8, bitmaps 0x1A6F4 and
// strings 0x1A6CC.
struct Category {
    std::string_view list;
    int icon;             // of custom_render_plugin, or 0
    const char* texture;  // in the resource, or null
    const char* text;     // in explore_plugin's resource
};
constexpr Category kCategories[] = {
    {"list_user", 1, nullptr, "msg_user"},
    {"list_sysconf", 2, nullptr, "msg_setting"},
    {"list_photo", 3, nullptr, "msg_photo"},
    {"list_music", 4, nullptr, "msg_music"},
    {"list_video", 5, nullptr, "msg_video"},
    {"list_tv", 35, nullptr, "msg_tv_video_service"},
    {"list_game", 6, nullptr, "msg_game"},
    {"list_network", 7, nullptr, "msg_net"},
    {"list_psn", 0, "tex_psn", "msg_psn"},
    {"list_friend", 8, nullptr, "msg_friend"},
};

// 0x9320. The TV category only stays if a user has turned it on (user setting
// 0x8D, bits 0x108) or the hard disk holds TV or video apps (0x8210). There are
// no users or hard disk contents yet, so neither can be true.
void RemoveCategories(paf::PhXmBar& bar) {
    for (int i = bar.count(); i-- > 0;) {
        if (bar.list_name(i) == "list_tv") bar.DeleteList(i);
    }
}

// 0x6F6C and 0x705C.
void SetIcons(paf::PhXmBar& bar) {
    const paf::View* const view = paf::View::Find("custom_render_plugin");
    const auto* render = view ? static_cast<const custom_render::Interface*>(
                                    view->GetInterface(custom_render::kInterface))
                              : nullptr;
    if (!render) paf::Log("xmb_plugin: custom_render_plugin is not available");
    for (int i = 0; i < bar.count(); ++i) {
        const auto category = std::ranges::find(kCategories, bar.list_name(i), &Category::list);
        if (category == std::end(kCategories)) continue;
        if (category->texture) {
            const auto image = g_view->GetTexture(category->texture);
            if (!image) {
                paf::Log("xmb_plugin: {}", image.error());
            } else if (gfx::Renderer* const renderer = gfx::Renderer::Current()) {
                bar.SetTexture(i, renderer->CreateTexture(image->width, image->height,
                                                          image->levels, image->pixels));
            }
        } else if (render && !render->set_icon(bar, i, category->icon)) {
            paf::Log("xmb_plugin: no icon for {}", bar.list_name(i));
        }
    }
}

paf::PhXmBar* Bar() {
    return g_view ? dynamic_cast<paf::PhXmBar*>(g_view->FindWidget("xmenu")) : nullptr;
}

// 0x6DD4 and 0x4710.
void SetLabels(paf::View& explore) {
    paf::PhXmBar* const bar = Bar();
    paf::PhFont* const font = paf::PhFont::Current();
    gfx::Renderer* const renderer = gfx::Renderer::Current();
    if (!bar || !font || !renderer) return;
    for (int i = 0; i < bar->count(); ++i) {
        const auto category = std::ranges::find(kCategories, bar->list_name(i), &Category::list);
        if (category == std::end(kCategories)) continue;
        const auto text = explore.GetString(category->text);
        if (!text) {
            paf::Log("xmb_plugin: {}", text.error());
            continue;
        }
        const auto drawn = font->DrawLine(*text, bar->label_size());
        if (!drawn) {
            paf::Log("xmb_plugin: {}: {}", category->text, drawn.error());
            continue;
        }
        const gfx::Image& image = drawn->image;
        bar->SetLabel(i, {renderer->CreateTexture(image.width, image.height, image.levels,
                                                  image.pixels),
                          drawn->centre,
                          {static_cast<float>(image.width), static_cast<float>(image.height), 0.0f}});
    }
}

// Part of 0x2838. The strip hides under the option menu (bits 0x30).
void ShowIndicator() {
    xmb::indicator::Show((g_state & xmb::kVisibility) != 0 && (g_state & 0x30) == 0, kMoveMs);
}

// Part of 0x2838. The numbers are from 0x17F50 on. Returns how long the icons and rows
// take, which are gone long before the bar itself is.
float SetVisible(paf::PhXmBar& bar, bool visible, bool login) {
    constexpr float kAway = 3.0f;
    const paf::FrameClock& clock = paf::FrameClock::Current();
    if (visible && login) {
        bar.ShowFade(500.0f, clock, 240.0f);
        bar.SetNear(kAway, 0.0f, clock);
        bar.SetNear(0.0f, 500.0f, clock, 240.0f);
        return 500.0f;
    } else if (visible) {
        bar.ShowFade(kMoveMs * 1.2f, clock);
        bar.SetNear(0.0f, kMoveMs * 1.5f, clock);
        return kMoveMs;
    } else if (login) {
        bar.HideFade(380.0f, clock);
        return 380.0f;
    }
    bar.HideFade(kMoveMs * 10.0f, clock);
    bar.SetNear(kAway, kMoveMs * 1.5f, clock, 10.0f);
    return kMoveMs * 1.5f;
}

// The last parts of 0x2838 for all but the depth of submenus.
void ShowParts(paf::PhXmBar& bar, float ms, unsigned mask) {
    const float shown = (g_state & xmb::kVisibility) != 0 ? 1.0f : 0.0f;
    bar.SetTopAlpha(shown, (g_state & xmb::kDepth) != 0 ? 0.0f : shown, ms,
                    paf::FrameClock::Current());
    const paf::View* const view = paf::View::Find("explore_plugin");
    if (const auto* const explore = view ? static_cast<const explore::Interface*>(
                                               view->GetInterface(explore::kInterface))
                                         : nullptr) {
        explore->on_state(bar, ms, g_state, mask);
    }
}

// 0x2838. Only the depth of submenus, showing and hiding it all, and a question over it
// exist so far.
void SetState(unsigned value, unsigned mask) {
    paf::PhXmBar* const bar = Bar();
    const unsigned before = g_state;
    const unsigned now = (before & ~mask) | (value & mask);
    if (!bar || now == before) return;
    constexpr unsigned kParts = xmb::kVisibility | xmb::kAside;
    const unsigned seen = now & xmb::kVisibility, aside = now & xmb::kAside;
    if (((now ^ before) & ~(xmb::kDepth | kParts)) || (seen != 0 && seen != xmb::kShown) ||
        (aside != 0 && (aside != xmb::kQuestion || seen != 0))) {
        paf::Log("xmb_plugin: state {:#x} is not implemented", now);
        return;
    }
    if ((now ^ before) & kParts) {
        const float ms =
            aside != 0 ? kMoveMs : SetVisible(*bar, seen != 0, (mask & xmb::kLogin) != 0);
        g_state = (before & ~kParts) | seen | aside;
        ShowIndicator();
        ShowParts(*bar, ms, mask);
        if (((now ^ before) & xmb::kDepth) == 0) return;
    }
    // The firmware tells every category. The others are out of sight.
    const paf::View* const view = paf::View::Find("category_setting_plugin");
    const auto* const settings = view ? static_cast<const category_setting::Interface*>(
                                            view->GetInterface(category_setting::kInterface))
                                      : nullptr;
    const int depth = static_cast<int>(now & xmb::kDepth);
    if (settings && depth == 0) settings->restore_labels();
    if (settings && (before & xmb::kDepth) == 0) settings->release_labels();
    bar->SetDepth(depth, kMoveMs, paf::FrameClock::Current());
    g_state = now;
    ShowIndicator();
    if (settings && bar->list_name(bar->current()) == "list_sysconf") {
        settings->on_state(kMoveMs, now, mask);
    }
}

void Show() {
    if (!g_view->PageOpen("page_xmb")) return;
    paf::PhXmBar* const bar = Bar();
    if (!bar) return;
    xmb::indicator::Open(*g_view);
    RemoveCategories(*bar);
    // Hidden when the page is made (0x5A0C), shown when it becomes active (0x66F8
    // and 0x2838).
    bar->HideFade(0.0f, paf::FrameClock::Current());
    bar->ShowFade(kFadeMs * 1.2f, paf::FrameClock::Current());
    g_state = xmb::kShown;
    ShowIndicator();
    SetIcons(*bar);
    bar->on_cursor_move = [bar](int now, int before) {
        // 0xA3E8.
        using enum custom_render::Particles::Direction;
        custom_render::MenuStep(now < before ? Left : Right);
        paf::Log("xmb_plugin: {} -> {}", bar->list_name(before), bar->list_name(now));
    };
    // The firmware then selects the last used category. On a first start that is
    // number 0, Users (0x603C), which is where the bar begins.
    bar->SetFocus();
    paf::View::Load({.name = "explore_plugin",
                     .module = "/dev_flash/vsh/module/explore_plugin.sprx",
                     .resource = "/dev_flash/vsh/resource/explore_plugin_full.rco",
                     .priority = 0x31},  // 0x14990
                    [](paf::View& view) {
                        SetLabels(view);
                        const auto* explore = static_cast<const explore::Interface*>(
                            view.GetInterface(explore::kInterface));
                        if (paf::PhXmBar* const bar = Bar(); bar && explore) explore->load(*bar);
                    });
    paf::View::Load({.name = "category_setting_plugin",
                     .module = "/dev_flash/vsh/module/category_setting_plugin.sprx",
                     .resource = "/dev_flash/vsh/resource/category_setting_plugin.rco"},
                    [](paf::View& view) {
                        const auto* settings = static_cast<const category_setting::Interface*>(
                            view.GetInterface(category_setting::kInterface));
                        paf::PhXmBar* const bar = Bar();
                        const int list = bar ? bar->FindList("list_sysconf") : -1;
                        if (settings && list >= 0) settings->create(bar->items(list), 0);
                    });
}

// 0x4BD8.
void Command(int command) {
    switch (command) {
        case xmb::kShow:
        case xmb::kShowAfterRestart:
            Show();
            break;
        case xmb::kReturn:
            SetState(xmb::kShown, xmb::kDepth | xmb::kVisibility);
            if (paf::PhXmBar* const bar = Bar()) bar->SetFocus();
            break;
        case xmb::kReportFocus:  // nothing listens yet
            break;
        default:
            paf::Log("xmb_plugin: command {:#x} is not implemented", command);
    }
}

xmb::Interface g_xmb{
    .command = Command, .state = [] { return g_state; }, .set_state = SetState};

// 0x1ADE0 on. These are the ones that Users, Settings, PSN and
// Friends open.
struct Module {
    int id;
    const char* name;
    int priority = 100;  // of its pages, set by functions from 0x14A1C on
    bool alone = false;  // the XMB hides while it is there
};
constexpr Module kModules[] = {
    {xmb::kUser, "user_plugin", 100, true},
    {xmb::kSysconf, "sysconf_plugin", 0x31},
    {xmb::kNetconf, "netconf_plugin", 0x32},
    {xmb::kSoftwareUpdate, "software_update_plugin", 0x62},
    {xmb::kEdy, "edy_plugin"},
    {xmb::kFriendIm, "friendim_plugin", 0x32, true},
    {xmb::kNpSignIn, "npsignin_plugin", 100, true},
    {xmb::kProfile, "profile_plugin", 0x32},
};

struct Request {
    xmb::ModuleLoaded loaded;
    const void* argument;
};
std::optional<Request> g_request;  // one at a time

const Module* FindModule(int id) {
    const auto found = std::ranges::find(kModules, id, &Module::id);
    return found == std::end(kModules) ? nullptr : &*found;
}

void Hide(bool hide) {
    SetState(hide ? 0 : xmb::kShown, xmb::kVisibility);
    if (paf::PhXmBar* const bar = Bar(); bar && !hide) bar->SetFocus();
    if (hide) paf::PhWidget::ClearFocus();
}

void FinishRequest(bool ok) {
    if (const auto request = std::exchange(g_request, {})) request->loaded(ok, request->argument);
}

xmb::ModuleInterface g_modules{
    .is_loaded =
        [](int id) {
            const Module* const module = FindModule(id);
            return module && paf::View::Find(module->name);
        },
    .load =
        [](int id, xmb::ModuleLoaded loaded, const void* argument) {
            const Module* const module = FindModule(id);
            if (!module || g_request) return;
            g_request = {loaded, argument};
            if (module->alone) Hide(true);
            const std::string name = module->name;
            paf::View::Load({.name = name,
                             .module = "/dev_flash/vsh/module/" + name + ".sprx",
                             .resource = "/dev_flash/vsh/resource/" + name + ".rco",
                             .priority = module->priority},
                            [](paf::View&) { FinishRequest(true); },
                            [] {
                                if (paf::PhWidget::Focused() == nullptr) Hide(false);
                                FinishRequest(false);
                            });
        },
    .unload =
        [](int id) {
            const Module* const module = FindModule(id);
            if (!module) return;
            paf::View::Unload(module->name);
            if (module->alone) Hide(false);
        },
};

paf::ViewCallbacks g_callbacks{
    .init = [](paf::View* view) {
        g_view = view;
        view->SetInterface(xmb::kInterface, &g_xmb);
        view->SetInterface(xmb::kModuleInterface, &g_modules);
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
