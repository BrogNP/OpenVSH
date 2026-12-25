#include "paf/widget.h"

#include <algorithm>
#include <bit>
#include <utility>

namespace paf {
namespace {

PhWidget* g_focused = nullptr;

float ReadFloat(const Rco::Node& node, std::size_t offset) {
    return std::bit_cast<float>(node.U32(offset));
}

Vec3 ReadVec3(const Rco::Node& node, std::size_t offset) {
    return {ReadFloat(node, offset), ReadFloat(node, offset + 4), ReadFloat(node, offset + 8)};
}

// The low half picks a grid entry to add, the high half a factor to multiply
// by. Factor 0 is 1 and factor 1 is 0, so 0x0001xxxx means "table only".
// vsh.elf: 0x33FC30.
float ResolveValue(float authored, std::uint32_t id, const LayoutTable& table) {
    return table.Factor(id >> 16) * authored + table.Grid(id & 0xFFFF);
}

}  // namespace

Vec3 LayoutVec::Resolve(const LayoutTable& table) const {
    return {ResolveValue(authored.x, ids[0], table), ResolveValue(authored.y, ids[1], table),
            ResolveValue(authored.z, ids[2], table)};
}

WidgetAttributes WidgetAttributes::Read(const Rco::Node& node) {
    WidgetAttributes a;
    a.position.authored = ReadVec3(node, 0x00);
    for (std::size_t i = 0; i < 4; ++i) a.colour[i] = ReadFloat(node, 0x0C + 4 * i);
    a.size.authored = ReadVec3(node, 0x1C);
    a.scale = ReadVec3(node, 0x28);
    a.anchor = node.U16(0x34);
    // 0x38 is the onInit event.
    for (std::size_t i = 0; i < 3; ++i) {
        a.position.ids[i] = node.U32(0x40 + 4 * i);
        a.size.ids[i] = node.U32(0x4C + 4 * i);
    }
    return a;
}

void AnimatedPosition::Set(const Vec3& value) {
    value_ = value;
    timer_.reset();
}

void AnimatedPosition::MoveTo(const Vec3& target, float duration_ms, const FrameClock& clock,
                              Curve curve, float delay_ms) {
    from_ = value_;
    target_ = target;
    timer_.emplace(clock, duration_ms, delay_ms, curve);
}

void AnimatedPosition::Update(const FrameClock& clock) {
    if (!timer_) return;
    const float t = timer_->Step(clock);
    if (timer_->state() == PhTimer::State::Done) {
        Set(target_);
        return;
    }
    value_ = {from_.x + (target_.x - from_.x) * t, from_.y + (target_.y - from_.y) * t,
              from_.z + (target_.z - from_.z) * t};
}

void AnimatedValue::Set(float value) {
    value_ = value;
    timer_.reset();
}

void AnimatedValue::MoveTo(float target, float duration_ms, const FrameClock& clock,
                           Curve curve) {
    if (duration_ms <= 0.0f) return Set(target);
    from_ = value_;
    target_ = target;
    timer_.emplace(clock, duration_ms, 0.0f, curve);
}

void AnimatedValue::Update(const FrameClock& clock) {
    if (!timer_) return;
    const float t = timer_->Step(clock);
    if (timer_->state() == PhTimer::State::Done) return Set(target_);
    value_ = from_ * (1.0f - t) + target_ * t;
}

PhWidget::PhWidget(const Rco::Node& node, const LayoutTable& table)
    : name_(node.name), position_(WidgetAttributes::Read(node).position.Resolve(table)) {}

PhWidget::~PhWidget() {
    if (g_focused == this) g_focused = nullptr;
}

PhWidget* PhWidget::Focused() { return g_focused; }

void PhWidget::ClearFocus() {
    if (PhWidget* const before = std::exchange(g_focused, nullptr)) before->OnFocusOut();
}

void PhWidget::SetFocus() {
    if (g_focused == this) return;
    PhWidget* const before = std::exchange(g_focused, this);
    if (before) before->OnFocusOut();
    OnFocusIn();
}

PhWidget& PhWidget::AddChild(std::unique_ptr<PhWidget> child) {
    return *children_.emplace_back(std::move(child));
}

void PhWidget::UpdateChildren(const FrameClock& clock) {
    for (const auto& child : children_) child->Update(clock);
}

PhWidget* PhWidget::Find(std::string_view name) {
    if (name_ == name) return this;
    for (const auto& child : children_) {
        if (PhWidget* const found = child->Find(name)) return found;
    }
    return nullptr;
}

bool PhWidget::Contains(const PhWidget* widget) const {
    return this == widget || std::ranges::any_of(children_, [&](const auto& child) {
               return child->Contains(widget);
           });
}

void PhWidget::SetTimer(int id, float ms, std::function<void()> expired) {
    timers_.insert_or_assign(id, Timer{ms, std::move(expired)});
}

void PhWidget::UpdateTimers(const FrameClock& clock) {
    std::vector<std::function<void()>> due;
    CollectExpired(clock.GetFrameTime() * 1000.0f, due);
    for (const auto& expired : due) expired();
}

void PhWidget::CollectExpired(float ms, std::vector<std::function<void()>>& due) {
    for (auto timer = timers_.begin(); timer != timers_.end();) {
        timer->second.left_ms -= ms;
        if (timer->second.left_ms > 0.0f) {
            ++timer;
            continue;
        }
        due.push_back(std::move(timer->second.expired));
        timer = timers_.erase(timer);
    }
    for (const auto& child : children_) child->CollectExpired(ms, due);
}

void PhPlane::StartTextureAnimation(int frames, float frame_ms) {
    frames_ = frames;
    frame_ms_ = frame_ms;
    elapsed_ms_ = 0.0f;
}

void PhPlane::Update(const FrameClock& clock) {
    offset.Update(clock);
    alpha.Update(clock);
    angle.Update(clock);
    size_.Update(clock);
    elapsed_ms_ += clock.GetFrameTime() * 1000.0f;
    UpdateChildren(clock);
}

Vec3 PhPlane::Centre() const {
    const Vec3& from = position();
    const Vec3& by = offset.value();
    const int side = anchor_ & 0x0F;
    const float right = side == anchor::Right  ? -size().x / 2
                        : side == anchor::Left ? size().x / 2
                                               : 0.0f;
    const int end = anchor_ & 0xF0;
    const float up = end == anchor::Top      ? -size().y / 2
                     : end == anchor::Bottom ? size().y / 2
                                             : 0.0f;
    return {from.x + by.x + right, from.y + by.y + up, from.z + by.z};
}

void PhPlane::DrawAt(DrawContext& context, const Vec3& at) const {
    if (alpha.value() <= 0.0f) return;
    const float opacity = colour_[3] * alpha.value();
    if (texture_ && opacity * context.alpha >= kMinAlpha) {
        const Vec3 centre = Centre();
        const Vec3 where{at.x + centre.x, at.y + centre.y, at.z + centre.z};
        const std::array colour{colour_[0], colour_[1], colour_[2], opacity};
        const float height = 1.0f / static_cast<float>(frames_);
        const std::array region{0.0f, static_cast<float>(frame()) * height, 1.0f, height};
        if (blend_ == Blend::Soften) {
            DrawSoftened(context, *texture_, where, size(), colour);
        } else if (blend_ == Blend::Subtract) {
            DrawSubtracted(context, *texture_, where, size(), colour_[0] * opacity, region);
        } else if (parts_.x || parts_.y) {
            DrawParts(context, *texture_, texture_size_, parts_, where, size(), colour);
        } else {
            DrawSprite(context, *texture_, where, size(), colour, region, angle.value());
        }
    }
    if (children_.empty()) return;
    const Vec3& own = position();
    const Vec3& by = offset.value();
    const float above = std::exchange(context.alpha, context.alpha * alpha.value());
    for (const auto& child : children_) {
        child->DrawAt(context, {at.x + own.x + by.x, at.y + own.y + by.y, at.z + own.z + by.z});
    }
    context.alpha = above;
}

}  // namespace paf
