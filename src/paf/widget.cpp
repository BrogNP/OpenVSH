#include "paf/widget.h"

#include <bit>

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

void AnimatedPosition::MoveTo(const Vec3& target, float duration_ms, const FrameClock& clock) {
    from_ = value_;
    target_ = target;
    timer_.emplace(clock, duration_ms, 0.0f, Curve::Damp);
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

PhWidget::PhWidget(const Rco::Node& node, const LayoutTable& table)
    : name_(node.name), position_(WidgetAttributes::Read(node).position.Resolve(table)) {}

PhWidget::~PhWidget() {
    if (g_focused == this) g_focused = nullptr;
}

PhWidget* PhWidget::Focused() { return g_focused; }
void PhWidget::SetFocus() { g_focused = this; }

}  // namespace paf
