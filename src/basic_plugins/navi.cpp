#include "basic_plugins/navi.h"

#include "paf/key_repeat.h"
#include "paf/layout_table.h"
#include "paf/text.h"

#include <algorithm>
#include <array>
#include <utility>

namespace basic_plugins::navi {
namespace {

constexpr int kPriority = 0x14;
// The layout ids of 0x3D9C. The images start at least this far across, except that the
// triangle's text ends at the last one.
constexpr std::uint32_t kRectangleX = 0x284, kCrossX = 0x285, kCircleX = 0x286,
                        kTriangleEnd = 0x287;
constexpr std::uint32_t kGap = 0x288, kY = 0x289, kTextX = 0x28E;

enum Button { Cross, Circle, Triangle, Rectangle };
constexpr std::array<const char*, 4> kNames{"cross", "circle", "triangle", "rectangle"};
std::array<bool, 4> g_shown{};

Button ButtonOf(Hint hint) {
    using enum paf::KeyRepeat::KeyAssign;
    const auto* const keys = paf::KeyRepeat::Current();
    const bool cross = !keys || keys->key_assign() == CrossDecides;
    switch (hint) {
        case Hint::Enter: return cross ? Cross : Circle;
        case Hint::Back: return cross ? Circle : Cross;
        case Hint::Option: return Triangle;
        case Hint::View: return Rectangle;
    }
    return Cross;
}

template <typename T>
T* Find(Button button, const char* part) {
    const paf::View* const view = paf::View::Find("system_plugin");
    return view ? dynamic_cast<T*>(view->FindWidget(std::string(kNames[button]) + part))
                : nullptr;
}

// 0x3D9C. Each one makes room for the text before it, and the ones in the middle give
// way to the triangle.
void Place() {
    const paf::LayoutTable& table = paf::LayoutTable::Current();
    std::array<float, 4> width{}, x{};
    for (const Button button : {Cross, Circle, Triangle, Rectangle}) {
        const auto* const label = Find<paf::PhText>(button, "_label");
        if (!label) return;
        width[button] = label->extent().x;
    }
    const float text = table.Grid(kTextX), gap = table.Grid(kGap);
    x[Rectangle] = table.Grid(kRectangleX);
    x[Triangle] = table.Grid(kTriangleEnd) - width[Triangle] - text;
    x[Cross] = std::max(x[Rectangle] + text + width[Rectangle] + gap, table.Grid(kCrossX));
    const float after_cross = x[Cross] + text + width[Cross] + gap;
    x[Circle] = std::max(table.Grid(kCircleX), after_cross);
    const float after_circle = x[Circle] + text + width[Circle] + gap;
    if (x[Triangle] < after_circle) {
        x[Circle] -= after_circle - x[Triangle];
        if (x[Circle] < after_cross) x[Cross] -= after_cross - x[Circle];
    }
    for (const Button button : {Cross, Circle, Triangle, Rectangle}) {
        if (auto* const plane = Find<paf::PhPlane>(button, "_shadow")) {
            plane->SetPosition({x[button], table.Grid(kY), 0.0f});
        }
    }
}

}  // namespace

void Open(paf::View& view) {
    g_shown = {};
    if (!view.PageOpen("page_btnnavi", kPriority)) return;
    for (const Button button : {Cross, Circle, Triangle, Rectangle}) {
        if (auto* const plane = Find<paf::PhPlane>(button, "_shadow")) {
            plane->SetSubtract(true);
            plane->alpha.Set(0.0f);
        }
    }
    Place();
}

bool Show(Hint hint, bool show) {
    paf::View* const view = paf::View::Find("system_plugin");
    if (!view) return false;
    const Button button = ButtonOf(hint);
    const bool before = std::exchange(g_shown[button], show);
    if (before != show) {
        view->PlayAnimation(std::string("anim_") + kNames[button] + (show ? "_show" : "_hide"));
    }
    Place();
    return before;
}

void SetText(Hint hint, std::u16string text) {
    auto* const label = Find<paf::PhText>(ButtonOf(hint), "_label");
    if (!label || label->text() == text) return;
    label->SetText(std::move(text));
    Place();
}

}  // namespace basic_plugins::navi
