#include "xmb_plugin/indicator.h"

#include "basic_plugins/interface.h"
#include "paf/layout_table.h"
#include "paf/text.h"
#include "vsh/date_time.h"

namespace xmb::indicator {
namespace {

constexpr int kPriority = 0x17;

constexpr float kResizeMs = 200.0f;              // 0x1803C
constexpr float kWidth = 462.0f;                 // 0x18024
constexpr float kHeight = 60.0f;                 // 0x18038; with a message it is 88
constexpr std::uint32_t kRight = 0x0C, kInner = 0x290;

paf::PhPlane* Plane(std::string_view name) {
    const paf::View* const view = paf::View::Find("xmb_plugin");
    return view ? dynamic_cast<paf::PhPlane*>(view->FindWidget(name)) : nullptr;
}

}  // namespace

void Open(paf::View& view) {
    if (!view.PageOpen("page_xmb_indicator", kPriority)) return;
    const paf::LayoutTable& table = paf::LayoutTable::Current();
    if (auto* const root = Plane("indicator")) root->alpha.Set(0.0f);
    if (auto* const base = Plane("indi_base")) {
        base->SetParts({.x = true, .y = true, .scale = table.Factor(5)});
    }
    if (auto* const clock = dynamic_cast<paf::PhText*>(view.FindWidget("clock"))) {
        const float offset = 4.0f * table.Factor(7);  // 0x18058
        clock->SetShadow({offset, -offset, 0.0f});
        vsh::ShowDateTime(*clock);
    }
    for (const char* const icon : {"message", "chat", "online", "avatar", "plus"}) {
        if (auto* const plane = Plane(icon)) plane->alpha.Set(0.0f);
    }
}

void Show(bool show, float ms) {
    const paf::FrameClock& clock = paf::FrameClock::Current();
    const paf::LayoutTable& table = paf::LayoutTable::Current();
    if (auto* const base = Plane("indi_base")) {
        base->ResizeTo({table.Grid(kRight) - table.Grid(kInner) + kWidth * table.Factor(7),
                        kHeight, 0.0f},
                       kResizeMs, clock);
    }
    if (auto* const root = Plane("indicator")) {
        root->alpha.MoveTo(show ? 1.0f : 0.0f, ms, clock, paf::Curve::Linear);
    }
    if (const auto* const system = basic_plugins::System()) system->show_clock(show);
}

}  // namespace xmb::indicator
