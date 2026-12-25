// npsignin_plugin.sprx: the pages that sign in to PSN. docs/research/friends.md.
#include "npsignin_plugin/interface.h"

#include "basic_plugins/interface.h"
#include "np/service.h"
#include "paf/controls.h"
#include "paf/custom_render.h"
#include "paf/export.h"
#include "paf/layout_table.h"
#include "paf/log.h"
#include "paf/menu_list.h"
#include "paf/module.h"
#include "paf/unicode.h"
#include "paf/view.h"
#include "vsh/message_dialog.h"
#include "xmb_plugin/interface.h"

#include <algorithm>
#include <string>
#include <string_view>

namespace {

using basic_plugins::Hint;
using vsh::MessageDialog;

constexpr float kFadeMs = 200.0f;
constexpr int kCloseTimer = 1, kSlowTimer = 2;
constexpr float kSlowMs = 35000.0f;  // 0x19D44
constexpr int kMaxId = 0x40, kMaxPassword = 0x1E;
// Layout ids of where the check boxes are and how wide they may be: 0x5524.
constexpr std::uint32_t kChecksY = 0x9F9, kChecksWidth = 0x9FA;

// How much larger a button is than its words: 0x5448.
constexpr std::uint32_t kButtonX = 0xA02, kButtonY = 0xA03;
constexpr std::uint32_t kLineSpacing = 0x9FF;  // 0x5C58
constexpr float kDisabledGrey = 0.25f;  // 0x19D40

constexpr const char* kSignInPage = "page_npsignin_signin";
constexpr const char* kSigningInPage = "page_npsignin_signining";
constexpr const char* kBackPage = "page_npsignin_background";

paf::View* g_view = nullptr;
bool g_closing = false;
bool g_button_first = true;  // 0x1CF68: it only gets the focus the first time
np::SignIn g_entered;

template <typename T>
T* Find(std::string_view name) {
    return dynamic_cast<T*>(g_view->FindWidget(name));
}
paf::PhEditBox* IdBox() { return Find<paf::PhEditBox>("edit_box_npsignin_id_email"); }
paf::PhEditBox* PasswordBox() { return Find<paf::PhEditBox>("edit_box_npsignin_password"); }
paf::PhCheckBoxList* Checks() { return Find<paf::PhCheckBoxList>("checkbox_list_npsignin"); }
paf::PhButton* SignInButton() { return Find<paf::PhButton>("button_npsignin_signin"); }
paf::PhButton* ResetButton() { return Find<paf::PhButton>("button_npsignin_reset_pw"); }

// The texts for errors are here or in msgdialog_plugin.
std::u16string String(std::string_view name) {
    if (const auto text = g_view->GetString(name)) return *text;
    if (const paf::View* const common = paf::View::Find("msgdialog_plugin")) {
        if (const auto text = common->GetString(name)) return *text;
    }
    paf::Log("npsignin_plugin: there is no text {}", name);
    return {};
}

// 0xDD04, by its numbers.
void ShowHints(int state) {
    const bool enter = state == 5 || state == 6;
    if (enter) {
        basic_plugins::SetHintText(Hint::Enter, state == 6 ? String("msg_edit")
                                                           : basic_plugins::String("msg_enter"));
    }
    if (state != 0) basic_plugins::SetHintText(Hint::Back, basic_plugins::String("msg_back"));
    basic_plugins::ShowHint(Hint::Enter, enter);
    basic_plugins::ShowHint(Hint::Back, state != 0);
}

bool Complete() {
    const auto* const id = IdBox();
    const auto* const password = PasswordBox();
    return id && password && !id->text().empty() && !password->text().empty();
}

// The words of the button are dark until it can be used. 0x511C.
void ShowComplete() {
    const float shade = Complete() ? 1.0f : kDisabledGrey;
    if (auto* const button = SignInButton()) button->SetTextColour({shade, shade, shade, 1.0f});
}

// 0x7370 and 0x8F7C, with 0x5448.
void OnInitButton(paf::View*, const paf::EventArgs& args) {
    auto* const button = dynamic_cast<paf::PhButton*>(args.widget);
    if (!button) return;
    const paf::LayoutTable& table = paf::LayoutTable::Current();
    button->SetParts({.x = true});
    button->SetSize({button->text().extent().x + table.Grid(kButtonX), table.Grid(kButtonY), 0.0f});
    ShowComplete();
}

// 0x5938.
void Close() {
    if (g_closing) return;
    g_closing = true;
    ShowHints(0);
    paf::PhWidget::ClearFocus();
    const paf::FrameClock& clock = paf::FrameClock::Current();
    for (const char* const page : {kSignInPage, kSigningInPage, kBackPage}) {
        if (paf::PhWidget* const root = g_view->PageRoot(page)) {
            root->FadeTo(0.0f, kFadeMs, clock, paf::Curve::Linear);
        }
    }
    const auto unload = [] {
        if (const auto* const modules = xmb::Get<xmb::ModuleInterface>(xmb::kModuleInterface)) {
            modules->unload(xmb::kNpSignIn);
        }
    };
    if (paf::PhWidget* const back = g_view->PageRoot(kBackPage)) {
        back->SetTimer(kCloseTimer, kFadeMs, unload);
    } else {
        unload();
    }
}

void OpenPage(const char* page) {
    if (!g_view->PageOpen(page)) return;
    if (paf::PhWidget* const root = g_view->PageRoot(page)) {
        const paf::FrameClock& clock = paf::FrameClock::Current();
        root->FadeTo(0.0f, 0.0f, clock, paf::Curve::Linear);
        root->FadeTo(1.0f, kFadeMs, clock, paf::Curve::Linear);
    }
}

// 0x611C, 0x4AA0 and 0x5E44.
void OnInitSignIn(paf::View*, const paf::EventArgs&) {
    paf::PhEditBox* const id = IdBox();
    paf::PhEditBox* const password = PasswordBox();
    if (id) {
        id->SetLimit(kMaxId);
        id->SetTitle(String("msg_id_email"));
        id->SetText(paf::Utf16(g_entered.id).value_or(u""));
    }
    if (password) {
        password->SetLimit(kMaxPassword);
        password->SetTitle(String("msg_pw"));
        password->SetHidden(true);
        password->SetText(paf::Utf16(g_entered.password).value_or(u""));
    }
}

void OnInitChecks(paf::View*, const paf::EventArgs&) {
    paf::PhCheckBoxList* const list = Checks();
    if (!list) return;
    list->AddCheckBox(String("msg_automatic_signin_from_next_time"));
    list->AddCheckBox(String("msg_save_pw2"));
    list->SetCheck(0, g_entered.automatic, false);
    list->SetCheck(1, g_entered.automatic || g_entered.save_password, false);
    list->SetEnabled(1, !g_entered.automatic);
    // 0x5524. The box and the words together are in the middle.
    const paf::LayoutTable& table = paf::LayoutTable::Current();
    const float width = std::min(list->RowWidth(), table.Grid(kChecksWidth));
    list->SetPosition({list->BoxWidth() - width * 0.5f, table.Grid(kChecksY), 0.0f});
}

// 0x7BD4.
void OnActivateSignIn(paf::View* view, const paf::EventArgs&) {
    const np::Service* const service = np::Service::Current();
    if (!service || !service->has_account()) {
        MessageDialog::Open(*view, kSignInPage,
                            {.text = String("msg_error_no_signup"),
                             .type = MessageDialog::Type::Message,
                             .closed = [](int) { Close(); }});
        return ShowHints(4);
    }
    paf::PhEditBox* const id = IdBox();
    paf::PhEditBox* const password = PasswordBox();
    if (!id || !password) return;
    ShowComplete();
    (id->text().empty() ? id : password)->SetFocus();
    ShowHints(6);
    if (Complete() && g_entered.automatic && g_button_first) {
        if (paf::PhButton* const button = SignInButton()) button->SetFocus();
        ShowHints(5);
    }
    g_button_first = false;
}

// 0x6088.
void OnCancelSignIn(paf::View*, const paf::EventArgs& args) {
    if (args.repeat || g_closing) return;
    basic_plugins::PlaySound("snd_cancel");
    Close();
}

void Edit(paf::PhEditBox* box, const paf::EventArgs& args) {
    if (args.repeat || g_closing || !box) return;
    ShowHints(0);
    box->on_edit_end = [](bool) {
        ShowComplete();
        ShowHints(6);
    };
    box->BeginEdit();
}

// 0x830C.
void OnCheck(paf::View*, const paf::EventArgs& args) {
    paf::PhCheckBoxList* const list = Checks();
    if (!list) return;
    basic_plugins::PlaySound(list->GetCheck(args.index) ? "snd_decide" : "snd_cancel");
    if (args.index == 0) {
        const bool automatic = list->GetCheck(0);
        if (automatic) list->SetCheck(1, true, true);
        list->SetEnabled(1, !automatic);
    }
}

// 0x7AF4.
void OnMoveChecks(paf::View*, const paf::EventArgs& args) {
    const paf::PhCheckBoxList* const list = Checks();
    if (list && args.index >= 0) ShowHints(list->enabled(args.index) ? 5 : 4);
}

// 0x7258.
void OnPushSignIn(paf::View* view, const paf::EventArgs& args) {
    if (args.repeat || g_closing || !Complete()) return;
    const paf::PhCheckBoxList* const list = Checks();
    g_entered = {.id = paf::Utf8(IdBox()->text()),
                 .password = paf::Utf8(PasswordBox()->text()),
                 .save_password = list && list->GetCheck(1),
                 .automatic = list && list->GetCheck(0)};
    view->PageClose(kSignInPage);
    OpenPage(kSigningInPage);
}

// The job's end, 0xC374.
void OnSignedIn(const std::string& error) {
    if (!g_view || g_closing) return;
    if (error.empty()) return Close();
    paf::PhWidget* const words = g_view->PageRoot(kSigningInPage);
    if (!words) return;
    words->FadeTo(0.0f, 0.0f, paf::FrameClock::Current(), paf::Curve::Linear);
    words->ClearTimer(kSlowTimer);
    MessageDialog::Open(*g_view, kSigningInPage,
                        {.text = String(error),
                         .type = MessageDialog::Type::Message,
                         .closed = [](int) {
                             g_view->PageClose(kSigningInPage);
                             OpenPage(kSignInPage);
                         }});
    ShowHints(4);
}

// 0x5C58. The lines start at the same place, and are in the middle together.
void OnInitSigningIn(paf::View*, const paf::EventArgs&) {
    auto* const text = Find<paf::PhText>("text_npsignin_signining");
    if (!text) return;
    text->SetAnchor(paf::anchor::Block);
    text->SetAlignment(paf::anchor::Left);
    text->SetWrap(true, paf::LayoutTable::Current().Grid(kLineSpacing));
    const std::u16string words = text->text();
    text->SetText({});
    text->SetText(words);
}

// 0x7614. The second text appears if it takes long.
void OnActivateSigningIn(paf::View*, const paf::EventArgs&) {
    np::Service* const service = np::Service::Current();
    auto* const slow = Find<paf::PhText>("text_npsignin_signining_timeout");
    if (!service || !slow) return Close();
    slow->alpha.Set(0.0f);
    if (paf::PhWidget* const root = g_view->PageRoot(kSigningInPage)) {
        root->SetFocus();
        root->SetTimer(kSlowTimer, kSlowMs, [slow] { slow->alpha.Set(1.0f); });
    }
    ShowHints(4);
    service->Begin(g_entered, OnSignedIn);
}

// 0x8188.
void OnCancelSigningIn(paf::View* view, const paf::EventArgs& args) {
    if (args.repeat || g_closing) return;
    if (np::Service* const service = np::Service::Current()) service->Cancel();
    basic_plugins::PlaySound("snd_cancel");
    view->PageClose(kSigningInPage);
    OpenPage(kSignInPage);
}

template <auto Get>
void FocusOn(paf::View*, const paf::EventArgs&) {
    paf::PhWidget* const widget = Get();
    if (!widget) return;
    paf::View::PlayDefaultSound(paf::DefaultSound::ControlMove);
    widget->SetFocus();
}

constexpr paf::ViewEvent kEvents[] = {
    {"OnInitPageNpSignin", OnInitSignIn},
    {"OnActivatePageNpSignin", OnActivateSignIn},
    {"OnCancelPageNpSignin", OnCancelSignIn},
    {"OnPushEditBoxIdMail",
     [](paf::View*, const paf::EventArgs& args) { Edit(IdBox(), args); }},
    {"OnInitEditBoxPassword", [](paf::View*, const paf::EventArgs&) {}},
    {"OnPushEditBoxPassword",
     [](paf::View*, const paf::EventArgs& args) { Edit(PasswordBox(), args); }},
    // 0x6860.
    {"OnFocusDownEditBoxPassword",
     [](paf::View* view, const paf::EventArgs& args) {
         FocusOn<Checks>(view, args);
         ShowHints(5);
     }},
    {"OnInitCheckBoxList", OnInitChecks},
    {"OnPushCheckBoxList", OnCheck},
    // 0x674C and 0x6648.
    {"OnFocusUpCheckBoxList",
     [](paf::View* view, const paf::EventArgs& args) {
         FocusOn<PasswordBox>(view, args);
         ShowHints(6);
     }},
    {"OnFocusDownCheckBoxList", FocusOn<SignInButton>},
    {"OnCursorMoveCheckBoxList", OnMoveChecks},
    {"OnInitButtonSignin", OnInitButton},
    {"OnInitButtonResetPw", OnInitButton},
    {"OnPushButtonSignin", OnPushSignIn},
    // 0x79BC.
    {"OnFocusUpButtonSignin",
     [](paf::View* view, const paf::EventArgs& args) {
         FocusOn<Checks>(view, args);
         if (paf::PhCheckBoxList* const list = Checks()) list->SetSelected(1);
     }},
    {"OnFocusDownButtonSignin", FocusOn<ResetButton>},
    // 0x626C.
    {"OnFocusInButtonSignin",
     [](paf::View*, const paf::EventArgs&) { ShowHints(Complete() ? 5 : 4); }},
    {"OnFocusOutButtonSignin",
     [](paf::View*, const paf::EventArgs&) {
         if (!Complete()) ShowHints(5);
     }},
    {"OnPushButtonResetPw",
     [](paf::View*, const paf::EventArgs&) {
         // It opens a page of Sony's in the browser, by way of page_npsignin_wait.
         paf::Log("npsignin_plugin: resetting the password is not implemented");
     }},
    {"OnFocusUpButtonResetPw", FocusOn<SignInButton>},
    {"OnInitPageNpSignining", OnInitSigningIn},
    {"OnActivatePageNpSignining", OnActivateSigningIn},
    {"OnCancelPageNpSignining", OnCancelSigningIn},
};

// The lines are planes that only have a colour.
void OpenBack() {
    OpenPage(kBackPage);
    const auto white = paf::CreateTexture({1, 1, 1, {0xFF, 0xFF, 0xFF, 0xFF}});
    if (!white) return;
    for (const char* const name :
         {"plane_npsignin_separation_upper", "plane_npsignin_separation_lower"}) {
        if (auto* const line = Find<paf::PhPlane>(name)) line->SetTexture(*white);
    }
}

npsignin::Interface g_interface{.open = [] {
    OpenBack();
    OpenPage(kSignInPage);
}};

paf::ViewCallbacks g_callbacks{
    .init = [](paf::View* view) {
        g_view = view;
        g_closing = false;
        g_button_first = true;
        g_entered = {};
        view->SetInterface(npsignin::kInterface, &g_interface);
        view->SetEvents(kEvents);
    },
    .start = nullptr,
    .unknown2 = nullptr,
    .stop = [](paf::View*) {
        g_view = nullptr;
        // It must not call back into this module any more.
        if (np::Service* const service = np::Service::Current()) service->Cancel();
    },
};

}  // namespace

PRX_EXPORT int module_start(std::size_t, void* argp) {
    (*static_cast<paf::Module**>(argp))->SetInterface(1, &g_callbacks);
    return 0;
}

PRX_EXPORT int module_stop() { return 0; }
