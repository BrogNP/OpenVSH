#include "sysconf_plugin/setting_page.h"

#include "basic_plugins/interface.h"
#include "category_setting_plugin/interface.h"
#include "custom_render_plugin/interface.h"
#include "paf/key_repeat.h"
#include "paf/log.h"
#include "vsh/option_menu.h"
#include "xmb_plugin/interface.h"

#include <memory>

namespace sysconf {
namespace {

using Text = paf::PhXmItem::Text;

constexpr int kRowIcon = 0x17;
constexpr std::uint32_t kIconWidth = 0x41D, kIconHeight = 0x41E;
constexpr std::uint32_t kListX = 0x101, kListY = 0x102, kListZ = 0x103;
constexpr std::uint32_t kArrowWidth = 0x18A, kArrowHeight = 0x18B;
constexpr std::uint32_t kTitleX = 0x1A, kValueX = 0x5B, kValueGap = 0x4AE;

constexpr int kArrowFrames = 14;
constexpr float kArrowFrameMs = 100.0f;
constexpr float kArrowFadeMs = 100.0f;  // 0x14BF30
constexpr float kArrowSlide = 0.4f;     // 0x14BF34, of factor 22
constexpr float kArrowSlideMs = 120.0f;  // 0x14BF38
constexpr float kPollMs = 16.0f;         // 0x14BF3C
constexpr float kListFadeMs = 200.0f;    // 0x14BEEC
constexpr float kActivateMs = 200.0f;    // 0x14BEE0
constexpr int kReadyTimer = 3;

// While the options are open.
constexpr std::uint32_t kOptionsX = 0x454;
constexpr float kOthersBehind = 0.5f;  // 0x14BEE4
constexpr float kTextBehind = 0.4f;    // 0x14BF14 and 0x14BBC4

void AddArrow(paf::View& view, paf::PhXmList& list) {
    const paf::LayoutTable& table = paf::LayoutTable::Current();
    const paf::FrameClock& clock = paf::FrameClock::Current();
    auto arrow = std::make_unique<paf::PhPlane>("arrow");
    if (const auto image = view.GetTexture("tex_arrow_xmb")) {
        if (const auto texture = paf::CreateTexture(*image)) arrow->SetTexture(*texture);
    } else {
        paf::Log("sysconf_plugin: {}", image.error());
    }
    arrow->SetAnchor(paf::anchor::Right);
    arrow->SetSize({table.Grid(kArrowWidth), table.Grid(kArrowHeight), 0.0f});
    arrow->StartTextureAnimation(kArrowFrames, kArrowFrameMs);
    arrow->alpha.Set(0.0f);
    arrow->alpha.MoveTo(1.0f, kArrowFadeMs, clock, paf::Curve::Linear);
    arrow->offset.MoveTo({table.Factor(22) * kArrowSlide, 0.0f, 0.0f}, kArrowSlideMs, clock);
    list.AddChild(std::move(arrow));
}

const category_setting::RowInterface* Rows() {
    const paf::View* const view = paf::View::Find("category_setting_plugin");
    return view ? static_cast<const category_setting::RowInterface*>(
                      view->GetInterface(category_setting::kRowInterface))
                : nullptr;
}

}  // namespace

void SetUpList(paf::View& view, paf::PhXmList& list, int count, int current) {
    const paf::LayoutTable& table = paf::LayoutTable::Current();
    const paf::FrameClock& clock = paf::FrameClock::Current();
    list.SetItemType(2);
    list.SetPosition({table.Grid(kListX), table.Grid(kListY), table.Grid(kListZ)});
    list.SetItemNum(count, current, clock);
    list.SetShown(false, 0.0f, clock);
    AddArrow(view, list);
    paf::KeyRepeat* const keys = paf::KeyRepeat::Current();
    if (keys) keys->Lock();
    // 0xCD6B0 looks every 16 ms whether the icons have loaded. Ours always have.
    list.SetTimer(kReadyTimer, kPollMs, [&list, keys] {
        list.SetShown(true, kListFadeMs, paf::FrameClock::Current(), paf::Curve::Linear);
        if (keys) keys->Unlock();
    });
}

void SetRow(paf::PhXmItem& item, std::u16string_view title,
            const std::optional<std::u16string>& value) {
    const paf::LayoutTable& table = paf::LayoutTable::Current();
    item.SetIconSize({table.Grid(kIconWidth), table.Grid(kIconHeight), 0.0f});
    if (!custom_render::SetItemIcon(item, kRowIcon)) paf::Log("sysconf_plugin: no row icon");
    item.SetText(Text::Title, title);
    if (value) SetValue(item, *value);
}

void SetValue(paf::PhXmItem& item, std::u16string_view value) {
    const paf::LayoutTable& table = paf::LayoutTable::Current();
    // A title that reaches the value hides it.
    const float room = table.Grid(kValueX) - table.Grid(kTitleX) - table.Grid(kValueGap);
    if (item.TextWidth(Text::Title) < room) item.SetText(Text::Value, value);
}

void SetExplanation(paf::View& view, paf::PhXmList& list, const char* name, int before) {
    if (paf::PhXmItem* const old = list.item(before)) old->SetText(Text::Explanation, u"");
    paf::PhXmItem* const now = list.item(list.current());
    if (!now) return;
    if (const auto text = view.GetString(name)) {
        now->SetText(Text::Explanation, *text);
    } else {
        paf::Log("sysconf_plugin: {}", text.error());
    }
}

std::optional<std::u16string> OptionText(const paf::View& view, std::string_view page,
                                         std::size_t choice) {
    const paf::Rco* const resource = view.resource();
    if (!resource || page.empty()) return {};
    const paf::Rco::Node* node = resource->Find(paf::Rco::Page, page);
    // The page holds one plane, whose third child is the menu.
    for (const std::size_t child : {std::size_t{0}, std::size_t{2}, choice}) {
        if (!node || child >= node->children.size()) return {};
        node = &resource->node(node->children[child]);
    }
    auto text = view.GetText(*node);
    if (!text) {
        paf::Log("sysconf_plugin: {}", text.error());
        return {};
    }
    return *text;
}

void ActivateList(paf::PhXmList& list) {
    const paf::FrameClock& clock = paf::FrameClock::Current();
    list.SetValueLabelAlpha(1.0f, kActivateMs, clock);
    list.SetOtherLabelAlpha(1.0f, kActivateMs, clock);
    list.SetOtherItemAlpha(1.0f, kActivateMs, clock);
    list.FocusIn(clock);
}

void OpenOptions(paf::View& view, paf::PhXmList& list, std::string_view options) {
    if (list.item(list.current()) && vsh::OptionMenu::Open(view, options, kOptionsX)) {
        DimList(list);
    }
}

void DimList(paf::PhXmList& list) {
    const paf::FrameClock& clock = paf::FrameClock::Current();
    // 0xCD31C.
    list.SetValueLabelAlpha(0.0f, kActivateMs, clock);
    list.SetOtherLabelAlpha(0.0f, kActivateMs, clock);
    list.SetOtherItemAlpha(kOthersBehind, kActivateMs, clock);
    list.FocusOut();
    if (paf::PhXmItem* const item = list.item(list.current())) {
        item->SetFocusedAlpha(Text::Explanation, kTextBehind);  // 0xA8E18
        item->SetFocusedAlpha(Text::Title, kTextBehind);        // 0xCDCD4
    }
}

void CloseOptions(paf::View& view, paf::PhXmList& list, std::string_view options,
                  std::string_view page) {
    vsh::OptionMenu::Close(view, options, page);
    if (paf::PhXmItem* const item = list.item(list.current())) {
        item->SetFocusedAlpha(Text::Title, 1.0f);
        item->SetFocusedAlpha(Text::Explanation, 1.0f);
    }
}

int RememberedRow(int slot) {
    const auto* const rows = Rows();
    return rows ? rows->get(slot) : 0;
}

void Close(const paf::PhXmList& list, int slot) {
    basic_plugins::PlaySound("snd_cancel");
    if (const auto* const rows = Rows()) rows->set(slot, list.current());
    if (const auto* const modules = xmb::Get<xmb::ModuleInterface>(xmb::kModuleInterface)) {
        modules->unload(xmb::kSysconf);
    }
    if (const auto* const shell = xmb::Get<xmb::Interface>(xmb::kInterface)) {
        shell->command(xmb::kReturn);
        shell->command(xmb::kReportFocus);
    }
}

void StepEffect(int now, int before) {
    using enum custom_render::Particles::Direction;
    custom_render::MenuStep(now < before ? Up : Down);
}

}  // namespace sysconf
