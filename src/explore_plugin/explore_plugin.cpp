// explore_plugin.sprx: fills every category except Settings with rows. Only the ones
// in Users and the one for signing in can be chosen so far.
#include "basic_plugins/interface.h"
#include "custom_render_plugin/interface.h"
#include "explore_plugin/category.h"
#include "explore_plugin/interface.h"
#include "explore_plugin/rows.h"
#include "npsignin_plugin/interface.h"
#include "np/service.h"
#include "paf/export.h"
#include "paf/layout_table.h"
#include "paf/log.h"
#include "paf/module.h"
#include "paf/timer.h"
#include "paf/view.h"
#include "platform/path_resolver.h"
#include "user_plugin/interface.h"
#include "vsh/login.h"
#include "vsh/message_dialog.h"
#include "xmb_plugin/interface.h"
#include "xmbml/xmbml.h"
#include "xuser/users.h"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

constexpr float kInsertMs = 200.0f;  // 0x270994 and 0x270998

paf::View* g_view = nullptr;

// What fills each category on a retail console. 0x27A4AC, mode 1. Settings has
// its own plugin.
struct Category {
    std::string_view list;
    std::string_view url;
};
constexpr Category kCategories[] = {
    {"list_user", "category_user.xml#root"},
    {"list_photo", "category_photo.xml#root"},
    {"list_music", "category_music.xml#root"},
    {"list_video", "category_video.xml#root"},
    {"list_tv", "category_tv.xml#root"},
    {"list_game", "category_game.xml#root"},
    {"list_network", "category_network.xml#root"},
    {"list_psn", "category_psn.xml#root"},
    {"list_friend", "category_friend.xml#root"},
};

// The files read so far. Some categories share views, so they are kept until
// all have loaded.
class Files {
public:
    const xmbml::Document* Load(std::string_view name) {
        const auto [entry, is_new] = files_.try_emplace(std::string(name));
        if (!is_new) return entry->second ? &*entry->second : nullptr;
        const auto file = platform::PathResolver::Current()->Read(
            "/dev_flash/vsh/resource/explore/xmb/" + entry->first);
        auto document = file ? xmbml::Document::Parse(*file)
                             : std::expected<xmbml::Document, std::string>(
                                   std::unexpected(file.error()));
        if (!document) {
            paf::Log("explore_plugin: {}: {}", name, document.error());
            return nullptr;
        }
        entry->second = std::move(*document);
        return &*entry->second;
    }

private:
    std::map<std::string, std::optional<xmbml::Document>> files_;
};

// One category's rows. The class behind the firmware's has vtable 0x27B780.
class TopView {
public:
    explicit TopView(paf::PhXmList& list) : list_(list) {
        list_.SetItemType(1);
        list_.on_create_item = [this](paf::PhXmItem& item, int index) {
            explore::BuildRow(item, rows_[index], *g_view);
        };
        // 0x5C908.
        list_.on_focus_change = [](int now, int before) {
            using enum custom_render::Particles::Direction;
            custom_render::MenuStep(now < before ? Up : Down);
        };
        // 0x57BB0.
        default_on_scroll_ = std::exchange(
            list_.on_scroll, [] { basic_plugins::PlaySound("snd_cursor"); });
        list_.SetItemNum(0, 0, paf::FrameClock::Current());
    }
    // The list belongs to xmb_plugin, which outlives this view.
    ~TopView() {
        list_.SetItemNum(0, 0, paf::FrameClock::Current());
        list_.on_create_item = nullptr;
        list_.on_focus_change = nullptr;
        list_.on_push = nullptr;
        list_.on_scroll = std::move(default_on_scroll_);
    }
    const paf::PhXmList& list() const { return list_; }
    TopView(const TopView&) = delete;
    TopView& operator=(const TopView&) = delete;

    // The first row added keeps the focus while others appear around it, so
    // the order matters. 0x485A4 and 0x6D900.
    void Fill(const std::vector<explore::Segment>& segments) {
        std::vector<int> added(segments.size());
        for (const std::size_t i : explore::LoadOrder(segments)) {
            int index = 0;
            for (std::size_t before = 0; before < i; ++before) index += added[before];
            for (const explore::Row& row : segments[i].rows) {
                rows_.insert(rows_.begin() + index, row);
                list_.InsertItem(index++, kInsertMs, paf::FrameClock::Current());
                ++added[i];
            }
        }
    }

    // Takes these rows instead, without any movement.
    void Refill(const std::vector<explore::Segment>& segments, const std::string& id) {
        rows_.clear();
        for (const explore::Segment& segment : segments) {
            rows_.insert(rows_.end(), segment.rows.begin(), segment.rows.end());
        }
        const auto found = std::ranges::find(
            rows_, id, [](const explore::Row& row) { return row.attribute("id"); });
        list_.SetItemNum(static_cast<int>(rows_.size()),
                         found == rows_.end() ? 0 : static_cast<int>(found - rows_.begin()),
                         paf::FrameClock::Current());
        if (paf::PhWidget::Focused()) list_.FocusIn(paf::FrameClock::Current());
    }

    // The same for rows that change by themselves. The one of the same kind keeps the place.
    void Refresh(const std::vector<explore::Segment>& segments, bool has_focus) {
        const explore::Row before = rows_.empty() ? explore::Row() : rows_[list_.current()];
        rows_.clear();
        for (const explore::Segment& segment : segments) {
            rows_.insert(rows_.end(), segment.rows.begin(), segment.rows.end());
        }
        const auto found = std::ranges::find_if(rows_, [&](const explore::Row& row) {
            return row.type == before.type && row.attribute("info") == before.attribute("info");
        });
        list_.SetItemNum(static_cast<int>(rows_.size()),
                         found == rows_.end() ? 0 : static_cast<int>(found - rows_.begin()),
                         paf::FrameClock::Current());
        if (has_focus) list_.FocusIn(paf::FrameClock::Current());
    }

    // Calls `push` with the row that was chosen.
    void OnPush(void (*push)(const explore::Row&)) {
        list_.on_push = [this, push](bool repeat) {
            if (!repeat && !rows_.empty()) push(explore::Row(rows_[list_.current()]));
        };
    }

    // `current`: this is the category that the XMB shows. 0x6A528 and 0x6B6A8, without
    // submenus and the option menu.
    void OnState(bool current, float ms, unsigned state, unsigned mask) {
        const paf::FrameClock& clock = paf::FrameClock::Current();
        const paf::LayoutTable& table = paf::LayoutTable::Current();
        paf::PhXmItem* const focused = list_.item(list_.current());
        const bool visible = (state & xmb::kVisibility) != 0;
        const bool question = (state & xmb::kAside) == xmb::kQuestion;
        if (mask & xmb::kAside) {
            // The question stands beside the icon of the row it is about.
            if (question) {
                list_.SetFocusItemAlpha(1.0f, ms, clock);
                list_.SetOtherItemAlpha(0.0f, ms, clock);
                if (focused) {
                    focused->MoveIcon({table.Grid(0x1EE), table.Grid(0x1EF), 0.0f}, ms, clock);
                }
            } else if (!visible && current) {
                list_.SetShown(false, ms * 0.1f, clock);
            }
            if (focused) focused->SetLabelAlpha(question ? 0.0f : 1.0f, ms, clock);
        }
        if (question || (mask & xmb::kVisibility) == 0) return;
        list_.SetFocusItemAlpha(1.0f, ms, clock);
        list_.SetOtherItemAlpha(visible ? 1.0f : 0.0f, visible ? ms : ms * 0.5f, clock);
        if (visible && focused) focused->MoveIcon({}, ms, clock);
        if (current) list_.SetShown(visible, visible ? ms * 1.5f : ms, clock);
    }

private:
    paf::PhXmList& list_;
    std::vector<explore::Row> rows_;
    std::function<void()> default_on_scroll_;
};

std::vector<std::unique_ptr<TopView>> g_views;
TopView* g_users = nullptr;  // one of them
// The categories that depend on PSN, with their files.
std::map<std::string, TopView*> g_online;
std::optional<int> g_watch;

explore::Console DescribeConsole() {
    explore::Console console;
    if (const auto* const users = xuser::Users::Current()) {
        for (const xuser::User& user : users->list()) {
            console.people.push_back({.id = std::to_string(user.id),
                                      .name = user.name,
                                      .avatar = user.avatar,
                                      .logged_in = user.id == users->logged_in()});
        }
    }
    if (const np::Service* const service = np::Service::Current()) {
        console.has_account = service->has_account();
        console.signing_in = service->status() == np::Status::SigningIn;
        console.signed_in = service->status() == np::Status::SignedIn;
        console.friends = service->friends();
        console.messages = service->messages();
    }
    return console;
}

// 0x27A4AC, modes 1 and 3. With nobody logged in only the users are there, without the
// row that makes a new one.
std::string_view UrlOf(const Category& category) {
    const auto* const users = xuser::Users::Current();
    if (!users || users->logged_in() != 0) return category.url;
    return category.list == "list_user" ? "category_user_login.xml#root" : "";
}

// 0x5FA18, with the mask it uses.
void SetXmbState(unsigned state) {
    if (const auto* const shell = xmb::Get<xmb::Interface>(xmb::kInterface)) {
        shell->set_state(state, xmb::kVisibility | 0xC00);
    }
}

// 0x8F9B4, codes 1 and 2. The XMB goes away behind the question, all but the icon of the
// user, and only comes back if the answer is no.
void Ask(const char* question, std::uint32_t login) {
    static std::uint32_t g_login;
    g_login = login;
    if (!g_view->PageOpen("expage_message_dialog")) return;
    vsh::MessageDialog::Open(*g_view, "expage_message_dialog",
                             {.text = g_view->GetString(question).value_or(u""),
                              .type = vsh::MessageDialog::Type::YesNo,
                              .closed =
                                  [](int answer) {
                                      const bool yes = answer == vsh::MessageDialog::kYes;
                                      SetXmbState(yes ? 0 : xmb::kShown);
                                      if (yes) vsh::Login(g_login);
                                  },
                              .place = vsh::MessageDialog::Place::Beside});
    SetXmbState(xmb::kQuestion);
}

// 0x8DB08.
void PushUser(const explore::Row& row) {
    if (row.type != "x-user/user") return;
    const auto* const users = xuser::Users::Current();
    if (!users) return;
    const std::string_view text = row.attribute("id");
    std::uint32_t id = 0;
    std::from_chars(text.data(), text.data() + text.size(), id);
    if (id == 0) {
        const auto* const modules = xmb::Get<xmb::ModuleInterface>(xmb::kModuleInterface);
        if (!modules) return;
        modules->load(
            xmb::kUser,
            [](bool ok, const void*) {
                const paf::View* const view = ok ? paf::View::Find("user_plugin") : nullptr;
                if (view) {
                    static_cast<const user::Interface*>(view->GetInterface(user::kInterface))
                        ->command(user::kCreate);
                }
            },
            nullptr);
        return;
    }
    if (users->logged_in() == 0) return vsh::Login(id);
    if (users->list().size() < 2) return;
    if (id == users->logged_in()) return Ask("msg_logout_ask", 0);
    Ask("msg_login_ask", id);
}

// 0x184B0C, by way of 0x182E04, which says what each kind of row needs: plugin 0x23 to
// sign in, and 0x22 to make an account.
void PushSignIn(const explore::Row& row) {
    if (row.type != "x-xmb/xmlnpsignup" || row.attribute("info") != "regcam_reg") return;
    const auto* const modules = xmb::Get<xmb::ModuleInterface>(xmb::kModuleInterface);
    const auto account = row.attribute("account");
    if (account == "yes" && modules) {
        modules->load(
            xmb::kNpSignIn,
            [](bool ok, const void*) {
                const paf::View* const view = ok ? paf::View::Find("npsignin_plugin") : nullptr;
                if (view) {
                    static_cast<const npsignin::Interface*>(
                        view->GetInterface(npsignin::kInterface))
                        ->open();
                }
            },
            nullptr);
    } else if (account.empty()) {
        paf::Log("explore_plugin: signing up needs regcam_plugin, which is not implemented");
    } else if (account == "signed_in") {
        paf::Log("explore_plugin: account management is not implemented");
    }
}

void LoadCategory(paf::PhXmBar& bar, int index, Files& files) {
    const auto category = std::ranges::find(kCategories, bar.list_name(index), &Category::list);
    if (category == std::end(kCategories)) return;
    const std::string_view url = UrlOf(*category);
    if (url.empty()) return;
    const auto load = [&](std::string_view name) { return files.Load(name); };
    g_views.push_back(std::make_unique<TopView>(bar.items(index)));
    if (category->list == "list_user") {
        g_users = g_views.back().get();
        g_users->OnPush(PushUser);
    }
    if (category->list == "list_psn" || category->list == "list_friend") {
        g_online[std::string(url)] = g_views.back().get();
        g_views.back()->OnPush(PushSignIn);
    }
    g_views.back()->Fill(explore::ReadCategory(url, load, DescribeConsole()));
}

// When the user has signed in or out.
void ShowOnline() {
    const paf::View* const xmb = paf::View::Find("xmb_plugin");
    const auto* const bar = xmb ? dynamic_cast<paf::PhXmBar*>(xmb->FindWidget("xmenu")) : nullptr;
    Files files;
    const auto load = [&](std::string_view name) { return files.Load(name); };
    for (const auto& [url, view] : g_online) {
        const bool focused = bar && paf::PhWidget::Focused() == bar && &bar->items(bar->current()) == &view->list();
        view->Refresh(explore::ReadCategory(url, load, DescribeConsole()), focused);
    }
}

void Load(paf::PhXmBar& bar) {
    Files files;
    g_users = nullptr;
    g_online.clear();
    if (np::Service* const service = np::Service::Current(); service && !g_watch) {
        g_watch = service->Watch(ShowOnline);
    }
    g_views.clear();
    LoadCategory(bar, bar.current(), files);
    for (int i = bar.count(); i-- > 0;) {
        if (i != bar.current()) LoadCategory(bar, i, files);
    }
}

void ShowUsers(std::uint32_t focus) {
    if (!g_users) return;
    Files files;
    const auto load = [&](std::string_view name) { return files.Load(name); };
    g_users->Refill(explore::ReadCategory(UrlOf(kCategories[0]), load, DescribeConsole()),
                    std::to_string(focus));
}

void OnState(paf::PhXmBar& bar, float ms, unsigned state, unsigned mask) {
    const paf::PhXmList* const current = &bar.items(bar.current());
    for (const auto& view : g_views) view->OnState(&view->list() == current, ms, state, mask);
}

explore::Interface g_interface{.load = Load, .on_state = OnState, .show_users = ShowUsers};

paf::ViewCallbacks g_callbacks{
    .init = [](paf::View* view) {
        g_view = view;
        view->SetInterface(explore::kInterface, &g_interface);
    },
    .start = nullptr,
    .unknown2 = nullptr,
    .stop = [](paf::View*) {
        if (np::Service* const service = np::Service::Current(); service && g_watch) {
            service->Unwatch(*g_watch);
        }
        g_watch.reset();
        g_users = nullptr;
        g_online.clear();
        g_views.clear();
        g_view = nullptr;
    },
};

}  // namespace

PRX_EXPORT int module_start(std::size_t, void* argp) {
    (*static_cast<paf::Module**>(argp))->SetInterface(1, &g_callbacks);
    return 0;
}

PRX_EXPORT int module_stop() { return 0; }
