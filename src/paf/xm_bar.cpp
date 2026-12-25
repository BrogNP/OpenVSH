#include "paf/xm_bar.h"

#include <algorithm>

namespace paf {
namespace {

// Layout ids for the category icon: styles 0x84 and 0x85 (0x3B6B64), the
// positions when selected and not, and 0x86 (0x3EDEC4), the size. Their
// authored values are 0.
constexpr std::uint32_t kFocusedY = 0x97;
constexpr std::uint32_t kUnfocusedY = 0x98;
constexpr std::uint32_t kWidth = 0x8C;
constexpr std::uint32_t kHeight = 0x8D;
// The name: style 0x88 and text size 0, both from 0x3EDEC4.
constexpr std::uint32_t kLabelY = 0x99;
constexpr std::uint32_t kLabelSize = 0x15;

// 0x3ED310 scales the size, and 0x3EE1D8 sets the opacity.
constexpr float kFocusedScale = 0.96f;   // 0x68FBD4
constexpr float kUnfocusedScale = 0.7f;  // 0x68FBD8, on top of the first
constexpr float kUnfocusedAlpha = 0.7f;  // 0x68FC10

constexpr float kMinTextAlpha = 0.03f;   // 0x68E6FC

Vec3 Mix(const Vec3& a, const Vec3& b, float t) {
    return {a.x * (1.0f - t) + b.x * t, a.y * (1.0f - t) + b.y * t, a.z * (1.0f - t) + b.z * t};
}

float ToByteAndBack(float value) {
    return static_cast<float>(static_cast<int>(value * 255.0f)) / 255.0f;
}

}  // namespace

XmListAppear::XmListAppear(const LayoutTable& table) {
    const Vec3 size{table.Grid(kWidth) * kFocusedScale, table.Grid(kHeight) * kFocusedScale, 0.0f};
    focused_ = {{0.0f, table.Grid(kFocusedY), 0.0f}, size, 1.0f, 1.0f};
    unfocused_ = {{0.0f, table.Grid(kUnfocusedY), 0.0f},
                  {size.x * kUnfocusedScale, size.y * kUnfocusedScale, 0.0f},
                  kUnfocusedAlpha, 0.0f};
    SetFocused(false);
}

void XmListAppear::SetFocused(bool focused) {
    now_ = focused ? focused_ : unfocused_;
    timer_.reset();
}

void XmListAppear::SetFocused(bool focused, float duration_ms, const FrameClock& clock) {
    if (duration_ms <= 0.0f) return SetFocused(focused);
    from_ = now_;
    target_ = focused ? focused_ : unfocused_;
    timer_.emplace(clock, duration_ms, 0.0f, Curve::Damp);
}

// 0x3ECD40 and 0x3ECA4C.
void XmListAppear::Update(const FrameClock& clock) {
    if (!timer_) return;
    const float t = timer_->Step(clock);
    if (timer_->state() == PhTimer::State::Done) {
        now_ = target_;
        timer_.reset();
        return;
    }
    now_ = {Mix(from_.position, target_.position, t), Mix(from_.size, target_.size, t),
            from_.alpha * (1.0f - t) + target_.alpha * t,
            from_.label_alpha * (1.0f - t) + target_.label_alpha * t};
}

// Stored as a byte when set (0x36EE64) and again when drawn (0x36DF30).
float XmListAppear::DrawnAlpha() const { return ToByteAndBack(ToByteAndBack(now_.alpha)); }

// The same for text: 0x38BBE0 and 0x3909D8.
float XmListAppear::DrawnLabelAlpha() const {
    return ToByteAndBack(ToByteAndBack(now_.label_alpha));
}

PhXmBar::PhXmBar(const Rco& rco, const Rco::Node& node, const LayoutTable& table)
    : PhWidget(node, table),
      spacing_(table.Factor(10)),
      gap_left_(table.Factor(11)),
      gap_right_(table.Factor(12)),
      depth_x_(table.Factor(22)),
      depth_y_(table.Factor(26)),
      near_(table.Factor(25)),
      label_y_(table.Grid(kLabelY)),
      label_size_(table.Grid(kLabelSize)) {
    // The node also stores a list count at 0x58. The firmware creates that many
    // lists and then fills them from the children; the two always match here.
    for (const std::uint32_t child : node.children) {
        const Rco::Node& list = rco.node(child);
        if (list.type != Rco::XList) continue;
        lists_.push_back({list.name, {}, XmListAppear(table),
                          std::make_unique<PhXmList>(list.name, table), nullptr, {}, {}});
        lists_.back().items->on_scroll = [this] {
            if (on_scroll) on_scroll();
        };
    }
    Jump(0);
}

// Where a list sits relative to the origin while current_ is selected.
float PhXmBar::ListX(int index) const {
    const float x = spacing_ * static_cast<float>(index);
    return index < current_ ? x - gap_left_ : index > current_ ? x + gap_right_ : x;
}

void PhXmBar::Jump(int index) {
    current_ = index;
    origin_.Set({-spacing_ * static_cast<float>(index), 0.0f, 0.0f});
    for (int i = 0; i < count(); ++i) {
        lists_[i].position.Set({ListX(i), 0.0f, 0.0f});
        lists_[i].appear.SetFocused(i == index);
        lists_[i].items->SetShown(i == index, 0.0f, FrameClock::Current());
        if (i == index) {
            lists_[i].items->FocusIn(FrameClock::Current());
        } else {
            lists_[i].items->FocusOut();
        }
    }
}

void PhXmBar::DeleteList(int index) {
    if (index < 0 || index >= count() || count() < 2) return;
    lists_.erase(lists_.begin() + index);
    // As in the firmware, removing a list before the current one leaves the
    // index alone, which selects the next category.
    Jump(std::min(current_, count() - 1));
}

void PhXmBar::OnKeycode(const KeyEvent& event, const FrameClock& clock) {
    // Keys reach the selected list first, then the bar. 0x3AF01C.
    lists_[current_].items->OnKeycode(event, clock);
    if (!event.pressed) return;
    const bool left = event.code == Keycode::Left, right = event.code == Keycode::Right;
    if ((left && current_ > 0) || (right && current_ < count() - 1)) {
        if (on_scroll) on_scroll();
    }
    if (left) ScrollLeft(kScrollMs, clock);
    if (right) ScrollRight(kScrollMs, clock);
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
    lists_[previous].items->FocusOut();
    lists_[current_].items->FocusIn(clock);
    origin_.MoveTo({-spacing_ * static_cast<float>(current_), 0.0f, 0.0f}, duration_ms, clock);
    // Only the two lists that trade places move relative to the origin.
    for (const int i : {previous, current_}) {
        lists_[i].position.MoveTo({ListX(i), 0.0f, 0.0f}, duration_ms, clock);
        lists_[i].appear.SetFocused(i == current_, duration_ms, clock);
        lists_[i].items->SetShown(i == current_, duration_ms, clock);
    }
    if (on_cursor_move) on_cursor_move(current_, previous);
}

void PhXmBar::SetDepth(int depth, float duration_ms, const FrameClock& clock) {
    const float d = static_cast<float>(depth) + (depth > 1 ? 0.5f : 0.0f);
    const float shown = depth == 0 ? 1.0f : 0.0f;
    target_x_ = depth_x_ * d;
    shift_.MoveTo({target_x_, 0.0f, target_z_}, duration_ms, clock);
    top_label_alpha_.MoveTo(shown, duration_ms, clock);
    lists_[current_].items->SetLabelAlpha(shown, duration_ms, clock);
    SetTopAlpha(1.0f, shown, duration_ms, clock);
    for (int i = 0; i < count(); ++i) {
        if (i == current_) continue;
        lists_[i].position.MoveTo(
            {ListX(i) + spacing_ * 1.1f * d, depth_y_ * d, depth_x_ * 0.6f * d}, duration_ms,
            clock);
    }
}

void PhXmBar::SetTopAlpha(float selected, float others, float duration_ms,
                          const FrameClock& clock) {
    for (int i = 0; i < count(); ++i) {
        lists_[i].top_alpha.MoveTo(i == current_ ? selected : others, duration_ms, clock);
    }
}

void PhXmBar::SetNear(float steps, float duration_ms, const FrameClock& clock, float delay_ms) {
    target_z_ = near_ * steps;
    const Vec3 target{target_x_, 0.0f, target_z_};
    if (duration_ms <= 0.0f) {
        shift_.Set(target);
    } else {
        shift_.MoveTo(target, duration_ms, clock, Curve::Damp, delay_ms);
    }
}

void PhXmBar::SetFade(float alpha, float duration_ms, const FrameClock& clock, float delay_ms) {
    fade_target_ = alpha;
    fade_from_ = fade_;
    if (duration_ms <= 0.0f) {
        fade_ = alpha;
        fade_timer_.reset();
    } else {
        fade_timer_.emplace(clock, duration_ms, delay_ms, Curve::Damp);
    }
    lists_[current_].items->SetShown(alpha > 0.0f, duration_ms, clock);
}

void PhXmBar::Update(const FrameClock& clock) {
    if (fade_timer_) {
        const float t = fade_timer_->Step(clock);
        fade_ = fade_from_ * (1.0f - t) + fade_target_ * t;
        if (fade_timer_->state() == PhTimer::State::Done) {
            fade_ = fade_target_;
            fade_timer_.reset();
        }
    }
    origin_.Update(clock);
    shift_.Update(clock);
    top_label_alpha_.Update(clock);
    for (List& list : lists_) {
        list.top_alpha.Update(clock);
        list.position.Update(clock);
        list.appear.Update(clock);
        list.items->Update(clock);
    }
}

void PhXmBar::SetIcon(int index, std::unique_ptr<CustomDraw> icon) {
    lists_[index].icon = std::move(icon);
}

void PhXmBar::SetTexture(int index, gfx::TextureId texture) { lists_[index].texture = texture; }

void PhXmBar::Draw(DrawContext& context) const {
    for (int i = 0; i < count(); ++i) {
        const List& list = lists_[i];
        if (list.icon) {
            list.icon->Draw(context, IconPosition(i), IconSize(i), IconAlpha(i));
        } else if (list.texture) {
            DrawSprite(context, *list.texture, IconPosition(i), IconSize(i),
                       {1.0f, 1.0f, 1.0f, IconAlpha(i)});
        }
        if (list.label && LabelAlpha(i) >= kMinTextAlpha) {
            const Vec3 at = LabelPosition(i);
            const Vec3& offset = list.label->centre;
            DrawSprite(context, list.label->texture, {at.x + offset.x, at.y + offset.y, at.z},
                       list.label->size, {1.0f, 1.0f, 1.0f, LabelAlpha(i)});
        }
        list.items->DrawAt(context, ListPosition(i));
    }
}

int PhXmBar::FindList(std::string_view name) const {
    const auto found = std::ranges::find(lists_, name, &List::name);
    return found == lists_.end() ? -1 : static_cast<int>(found - lists_.begin());
}

Vec3 PhXmBar::ListPosition(int index) const {
    const Vec3& list = lists_[index].position.value();
    const Vec3& origin = origin_.value();
    return {position().x + shift_.value().x + origin.x + list.x,
            position().y + origin.y + list.y, shift_.value().z + list.z};
}

Vec3 PhXmBar::LabelPosition(int index) const {
    const Vec3 list = ListPosition(index);
    return {list.x, list.y + label_y_, list.z};
}

Vec3 PhXmBar::IconPosition(int index) const {
    const Vec3 list = ListPosition(index);
    const Vec3& icon = lists_[index].appear.position();
    return {list.x + icon.x, list.y + icon.y, list.z};
}

}  // namespace paf
