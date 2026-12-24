#include "paf/xm_bar.h"

namespace paf {
namespace {

// Layout ids PhXmList and its appearance give the category icon: styles 0x84
// (0x3B6B64) and 0x86 (0x3EDEC4). Their authored values are 0.
constexpr std::uint32_t kIconY = 0x97;
constexpr std::uint32_t kIconWidth = 0x8C;
constexpr std::uint32_t kIconHeight = 0x8D;

}  // namespace

PhXmBar::PhXmBar(const Rco& rco, const Rco::Node& node, const LayoutTable& table)
    : PhWidget(node, table),
      spacing_(table.Factor(10)),
      gap_left_(table.Factor(11)),
      gap_right_(table.Factor(12)),
      icon_offset_{0.0f, table.Grid(kIconY), 0.0f},
      icon_size_{table.Grid(kIconWidth), table.Grid(kIconHeight), 0.0f} {
    // The node also stores a list count at 0x58. The firmware creates that many
    // lists and then fills them from the children; the two always match here.
    for (const std::uint32_t child : node.children) {
        const Rco::Node& list = rco.node(child);
        if (list.type != Rco::XList) continue;
        const float x = spacing_ * static_cast<float>(lists_.size());
        lists_.push_back({list.name, {}, nullptr});
        lists_.back().position.Set({lists_.size() == 1 ? x : x + gap_right_, 0.0f, 0.0f});
    }
}

void PhXmBar::OnKeycode(const KeyEvent& event, const FrameClock& clock) {
    if (!event.pressed) return;
    if (event.code == Keycode::Left) ScrollLeft(kScrollMs, clock);
    if (event.code == Keycode::Right) ScrollRight(kScrollMs, clock);
}

bool PhXmBar::ScrollLeft(float duration_ms, const FrameClock& clock) {
    if (current_ <= 0) return false;
    Scroll(-1, duration_ms, clock);
    return true;
}

bool PhXmBar::ScrollRight(float duration_ms, const FrameClock& clock) {
    if (current_ >= count() - 1) return false;
    Scroll(1, duration_ms, clock);
    return true;
}

void PhXmBar::Scroll(int step, float duration_ms, const FrameClock& clock) {
    const int previous = current_;
    current_ += step;
    const float x = spacing_ * static_cast<float>(current_);
    origin_.MoveTo({-x, 0.0f, 0.0f}, duration_ms, clock);
    // Only the two lists that trade places move relative to the origin.
    lists_[current_].position.MoveTo({x, 0.0f, 0.0f}, duration_ms, clock);
    const float old_x = spacing_ * static_cast<float>(previous);
    lists_[previous].position.MoveTo({step > 0 ? old_x - gap_left_ : old_x + gap_right_, 0.0f, 0.0f},
                                     duration_ms, clock);
    if (on_cursor_move) on_cursor_move(current_, previous);
}

void PhXmBar::Update(const FrameClock& clock) {
    origin_.Update(clock);
    for (List& list : lists_) list.position.Update(clock);
}

void PhXmBar::SetIcon(int index, std::unique_ptr<CustomDraw> icon) {
    lists_[index].icon = std::move(icon);
}

void PhXmBar::Draw(DrawContext& context) const {
    for (int i = 0; i < count(); ++i) {
        // The firmware passes the list's own opacity, which nothing changes yet.
        if (lists_[i].icon) lists_[i].icon->Draw(context, IconPosition(i), icon_size_, 1.0f);
    }
}

Vec3 PhXmBar::IconPosition(int index) const {
    const Vec3& list = lists_[index].position.value();
    const Vec3& origin = origin_.value();
    return {position().x + origin.x + list.x + icon_offset_.x,
            position().y + origin.y + list.y + icon_offset_.y, 0.0f};
}

}  // namespace paf
