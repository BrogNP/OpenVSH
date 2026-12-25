// user_plugin.sprx: the page that creates a user. docs/research/users.md.
#include "user_plugin/interface.h"

#include "basic_plugins/interface.h"
#include "explore_plugin/interface.h"
#include "paf/controls.h"
#include "paf/export.h"
#include "paf/key_repeat.h"
#include "paf/layout_table.h"
#include "paf/log.h"
#include "paf/module.h"
#include "paf/unicode.h"
#include "paf/view.h"
#include "vsh/message_dialog.h"
#include "xmb_plugin/interface.h"
#include "xuser/users.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace {

using basic_plugins::Hint;
using vsh::MessageDialog;

constexpr std::uint32_t kButtonX = 0x1CC, kButtonY = 0x1CD;  // 0x2E1C
constexpr float kDisabledGrey = 0.25f;  // 0x6228
constexpr float kFadeMs = 200.0f;  // 0x6218
constexpr int kMaxName = 16;       // characters, not bytes
constexpr const char* kPicture = "/dev_flash/vsh/resource/explore/user/000.png";
constexpr int kCloseTimer = 1;

paf::View* g_view = nullptr;
MessageDialog* g_back = nullptr;     // 0x6664, what darkens the screen
std::u16string g_name_before;        // 0x6678
bool g_closing = false;

template <typename T>
T* Find(std::string_view name) {
    return dynamic_cast<T*>(g_view->FindWidget(name));
}

paf::PhPlane* Seat() { return Find<paf::PhPlane>("page_create_seat"); }
paf::PhEditBox* NameBox() { return Find<paf::PhEditBox>("create_title_user_name"); }
paf::PhButton* Button() { return Find<paf::PhButton>("create_btn_fix"); }

std::u16string String(const char* name) {
    auto text = g_view->GetString(name);
    if (!text) paf::Log("user_plugin: {}", text.error());
    return text.value_or(u"");
}

bool Full() {
    const auto* const users = xuser::Users::Current();
    return !users || users->list().size() >= xuser::Users::kMaxUsers;
}

// 0x29E4.
bool IsTaken(const std::u16string& name) {
    const auto* const users = xuser::Users::Current();
    return users && std::ranges::any_of(users->list(), [&](const xuser::User& user) {
               return paf::Utf16(user.name) == name;
           });
}

void ShowHints(bool enter, bool back) {
    basic_plugins::ShowHint(Hint::Enter, enter);
    basic_plugins::ShowHint(Hint::Back, back);
}

// 0xA70.
void Unload() {
    if (const auto* const modules = xmb::Get<xmb::ModuleInterface>(xmb::kModuleInterface)) {
        modules->unload(xmb::kUser);
    }
}

// 0x2168, with 0xB64. Everything fades, and then the plugin goes.
void Close() {
    if (g_closing) return;
    g_closing = true;
    ShowHints(false, false);
    paf::PhWidget::ClearFocus();
    if (g_back) g_back->Close();
    g_back = nullptr;
    paf::PhPlane* const seat = Seat();
    if (!seat) return Unload();
    seat->FadeTo(0.0f, kFadeMs, paf::FrameClock::Current(), paf::Curve::Linear);
    seat->SetTimer(kCloseTimer, kFadeMs, Unload);
}

void OpenError(const char* text, bool deep, void (*closed)(int)) {
    MessageDialog::Open(*g_view, "page_create",
                        {.text = String(text), .type = MessageDialog::Type::Message,
                         .closed = closed, .deep = deep});
}

// 0x7B0.
void EditName() {
    if (paf::PhEditBox* const box = NameBox()) box->BeginEdit();
}

// 0x3524. The name from before comes back, to be changed again.
void OnTakenClosed(int) {
    paf::PhEditBox* const box = NameBox();
    if (!box) return;
    box->SetText(g_name_before);
    box->SetFocus();
    EditName();
    ShowHints(true, true);
}

// 0x2E1C and 0x2B10. The button is a little larger than its words, which are dark while
// there is no name.
void ShowButton() {
    paf::PhButton* const button = Button();
    const paf::PhEditBox* const box = NameBox();
    if (!button || !box) return;
    const paf::LayoutTable& table = paf::LayoutTable::Current();
    button->SetParts({.x = true});
    button->SetSize({button->text().extent().x + table.Grid(kButtonX), table.Grid(kButtonY), 0.0f});
    const float shade = box->text().empty() ? kDisabledGrey : 1.0f;
    button->SetTextColour({shade, shade, shade, 1.0f});
}

// The part of 0x3C74 for coming back from the keyboard.
void OnEditEnd(bool) {
    ShowButton();
    paf::PhEditBox* const box = NameBox();
    if (!box || g_closing || !IsTaken(box->text())) return;
    OpenError("msg_error_other_username_create_pls", true, OnTakenClosed);
    ShowHints(false, true);
}

// 0x30C4.
void OnInit(paf::View* view, const paf::EventArgs&) {
    view->PageOpen("page_create_dialog");
    basic_plugins::SetHintText(Hint::Enter, basic_plugins::String("msg_enter"));
    basic_plugins::SetHintText(Hint::Back, basic_plugins::String("msg_back"));
    paf::PhPlane* const seat = Seat();
    if (seat) seat->alpha.Set(0.0f);
    if (Full()) {
        OpenError("msg_error_max_num_users_reached", false, [](int) { Close(); });
        ShowHints(false, true);
        return;
    }
    paf::PhEditBox* const box = NameBox();
    if (!box) return;
    const std::u16string pattern = String("msg_username_num");
    const auto mark = pattern.find(u"%1");
    std::u16string name;
    for (int number = 1; number <= static_cast<int>(xuser::Users::kMaxUsers); ++number) {
        name = pattern;
        if (mark != name.npos) {
            name.replace(mark, 2, paf::Utf16(std::to_string(number)).value_or(u""));
        }
        if (!IsTaken(name)) break;
    }
    box->SetLimit(kMaxName);
    box->SetTitle(String("msg_user_name"));
    box->SetText(name);
    box->on_edit_end = OnEditEnd;
}

// 0x3C74 and 0x1470.
void OnActivate(paf::View* view, const paf::EventArgs&) {
    if (Full() || g_back) return;
    g_back = MessageDialog::Open(*view, "page_create_dialog",
                                 {.text = {}, .type = MessageDialog::Type::Empty});
    if (g_back) g_back->SetBackAlpha(0.0f);
    if (paf::PhPlane* const seat = Seat()) {
        seat->FadeTo(1.0f, kFadeMs, paf::FrameClock::Current(), paf::Curve::Linear);
    }
    ShowButton();
    if (paf::PhButton* const button = Button()) button->SetFocus();
    ShowHints(true, true);
}

// 0x4230.
void OnCancel(paf::View*, const paf::EventArgs& args) {
    if (args.repeat || g_closing) return;
    if (args.widget && args.widget == Button()) basic_plugins::PlaySound("snd_cancel");
    Close();
}

// 0x406C, and 0x2288 for a new user. The console makes it in a job, which waits for
// the hard disk; here that takes no time.
void OnCreate(paf::View*, const paf::EventArgs& args) {
    paf::PhEditBox* const box = NameBox();
    xuser::Users* const users = xuser::Users::Current();
    if (args.repeat || g_closing || !box || !users || box->text().empty()) return;
    const auto made = users->Create(paf::Utf8(box->text()), kPicture);
    if (!made) {
        paf::Log("user_plugin: {}", made.error());
        OpenError("msg_error_new_user_create", true, [](int) { Close(); });
        ShowHints(false, true);
        return;
    }
    const paf::View* const explore = paf::View::Find("explore_plugin");
    if (const auto* const rows =
            explore ? static_cast<const explore::Interface*>(
                          explore->GetInterface(explore::kInterface))
                    : nullptr) {
        rows->show_users(*made);
    }
    Close();
}

// 0x2734.
void OnEdit(paf::View*, const paf::EventArgs& args) {
    if (args.repeat || g_closing) return;
    if (const paf::PhEditBox* const box = NameBox()) g_name_before = box->text();
    EditName();
}

constexpr paf::ViewEvent kEvents[] = {
    {"OnCreatePageInit", OnInit},
    {"OnCreatePageActivate", OnActivate},
    {"OnCreatePageCancel", OnCancel},
    {"OnCreatePageBtnFocusIn",
     [](paf::View*, const paf::EventArgs&) {
         basic_plugins::SetHintText(Hint::Enter, basic_plugins::String("msg_enter"));
     }},
    {"OnCreatePageBtnFocusOut", [](paf::View*, const paf::EventArgs&) {}},
    {"OnCreatePageBtnClick", OnCreate},
    {"OnCreatePageEditBtnFocusIn",
     [](paf::View*, const paf::EventArgs&) {
         basic_plugins::SetHintText(Hint::Enter, String("msg_edit"));
     }},
    {"OnCreatePageEditBtnClick", OnEdit},
};

user::Interface g_interface{.command = [](int command) {
    if (command == user::kCreate) {
        g_view->PageOpen("page_create");
    } else {
        paf::Log("user_plugin: command {:#x} is not implemented", command);
    }
}};

paf::ViewCallbacks g_callbacks{
    .init = [](paf::View* view) {
        g_view = view;
        g_back = nullptr;
        g_closing = false;
        view->SetInterface(user::kInterface, &g_interface);
        view->SetEvents(kEvents);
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
