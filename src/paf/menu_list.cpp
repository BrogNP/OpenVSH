#include "paf/menu_list.h"

#include "paf/controls.h"
#include "paf/custom_render.h"
#include "paf/font.h"
#include "paf/log.h"

#include <algorithm>
#include <map>
#include <utility>

namespace paf {
namespace {

// Where the node keeps the layout ids of the visible rows and the selected one.
constexpr std::size_t kVisibleRows = 0x70, kSelectedPos = 0x74;

constexpr float kScrollMs = 200.0f;  // 0x68F870

// Colours of the rows, 0x3DA0E0.
constexpr float kPlain = 0.9f, kSelected = 1.0f;
constexpr float kDisabled = 0.5f, kDisabledSelected = 0.25f;

// Check boxes: how far their right edge and middle are from the start of the words
// (0x3DDBEC), the distance of rows in a list that is not told one (0x3C87DC), and the
// time it takes to tick one (0x3DC938).
constexpr std::uint32_t kBoxX = 0xEF, kBoxY = 0xF0, kDefaultPitch = 0xC6, kDefaultSize = 0x14;
constexpr float kCheckMs = 116.2f;

// PhWidget::SetFocusAnim, 0x399EAC.
constexpr float kFocusScale = 1.06f;
constexpr float kFocusMs = 100.0f;

constexpr float kShadowGrey = 64.0f / 255.0f;  // 0xFF404040

}  // namespace

PhMenuList::PhMenuList(const Rco::Node& node, const LayoutTable& table)
    : PhWidget(node, table),
      visible_(static_cast<int>(table.Resolve(node.U32(kVisibleRows), 0.0f))),
      selected_pos_(static_cast<int>(table.Resolve(node.U32(kSelectedPos), 0.0f))) {}

void PhMenuList::Highlight(bool on, const FrameClock& clock) {
    glow_ = 0.0f;
    glow_timer_.reset();
    if (selected_ >= count()) return;
    AnimatedValue& scale = items_[selected_].scale;
    if (on) {
        glow_timer_.emplace(clock, kGlowMs, 0.0f, Curve::Linear, Repeat::PingPong);
        scale.Set(1.0f);
        scale.MoveTo(kFocusScale, kFocusMs, clock);
    } else if (scale.value() != 1.0f) {
        scale.Set(kFocusScale);
        scale.MoveTo(1.0f, kFocusMs, clock);
    }
}

void PhMenuList::SetSelected(int index) {
    if (index < 0 || index >= count()) return;
    const FrameClock& clock = FrameClock::Current();
    if (has_focus_) Highlight(false, clock);
    selected_ = index;
    if (has_focus_) Highlight(true, clock);
    top_.Set(static_cast<float>(index - selected_pos_));
    if (on_cursor_move) on_cursor_move(index);
}

void PhMenuList::ChangeSelected(int index, const FrameClock& clock) {
    Highlight(false, clock);
    items_[selected_].was_selected = true;
    selected_ = index;
    Highlight(true, clock);
    const auto row = static_cast<float>(index);
    const auto last = static_cast<float>(visible_ - 1);
    if (row < top()) {
        top_.MoveTo(row, kScrollMs, clock);
    } else if (row > top() + last) {
        top_.MoveTo(row - last, kScrollMs, clock);
    }
    if (on_cursor_move) on_cursor_move(index);
}

void PhMenuList::OnKeycode(const KeyEvent& event, const FrameClock& clock) {
    if (!event.pressed || items_.empty()) return;
    if (event.code == Keycode::Decide && !event.repeat) {
        if (!items_[selected_].enabled) return;
        if (on_push_sound) on_push_sound();
        if (on_push) on_push(selected_);
    } else if (event.code == Keycode::Up && selected_ > 0) {
        if (on_scroll_sound) on_scroll_sound();
        ChangeSelected(selected_ - 1, clock);
    } else if (event.code == Keycode::Down && selected_ < count() - 1) {
        if (on_scroll_sound) on_scroll_sound();
        ChangeSelected(selected_ + 1, clock);
    }
}

void PhMenuList::OnFocusIn() {
    has_focus_ = true;
    Highlight(true, FrameClock::Current());
}

// 0x3DA3C8. The row keeps its brighter colour.
void PhMenuList::OnFocusOut() {
    has_focus_ = false;
    Highlight(false, FrameClock::Current());
    if (selected_ < count()) items_[selected_].was_selected = true;
}

void PhMenuList::Update(const FrameClock& clock) {
    top_.Update(clock);
    for (Item& item : items_) item.scale.Update(clock);
    if (glow_timer_) glow_ = glow_timer_->Step(clock) * kGlowRange + kGlowDimmest;
    UpdateChildren(clock);
}

// 0x3C4D88: the visible rows are centred on the list's position.
float PhMenuList::RowY(int index) const {
    const PhFont* const font = PhFont::Current();
    const float height = font ? font->ascent() * text_size_ * 0.8f : 0.0f;
    return (static_cast<float>(visible_ - 1) * pitch_ - height) * 0.5f +
           (top() - static_cast<float>(index)) * pitch_;
}

// Each text is only drawn once, and kept for the next time the menu opens.
const TextSprite* PhMenuList::Draw(const std::u16string& text, float size) {
    static std::map<std::pair<float, std::u16string>, std::optional<TextSprite>> drawn;
    const auto [entry, is_new] = drawn.try_emplace({size, text});
    PhFont* const font = PhFont::Current();
    if (is_new && font) {
        const auto lines =
            font->DrawLines(text, {.size = size, .anchor = anchor::Left | anchor::Baseline});
        if (!lines) {
            Log("menu row: {}", lines.error());
        } else if (!lines->empty()) {
            entry->second = MakeTextSprite(lines->front(), true);
        }
    }
    return entry->second ? &*entry->second : nullptr;
}

void PhMenuList::DrawAt(DrawContext& context, const Vec3& at) const {
    const Vec3 from{at.x + position().x, at.y + position().y, at.z + position().z};
    for (int i = 0; i < count(); ++i) {
        const float row = static_cast<float>(i) - top();
        if (row <= -1.0f || row >= static_cast<float>(visible_)) continue;
        const Item& item = items_[i];
        const TextSprite* const image = Draw(item.text, item.look.text_size.value_or(text_size_));
        if (!image) continue;
        const float scale = item.scale.value();
        const float width = image->size.x, height = image->size.y;
        // Rows grow from the left edge of their image.
        const Vec3 centre{from.x + image->centre.x + width * 0.5f * (scale - 1.0f),
                          from.y + RowY(i) + image->centre.y, from.z};
        // A row that has been selected keeps a longer shadow: the firmware sets style
        // 0x39 when it stops being so.
        const float x = item.was_selected ? 4.0f : 3.0f, y = item.was_selected ? -5.0f : -3.0f;
        DrawTextShadow(context, *image, {centre.x + x, centre.y + y, centre.z}, scale, kShadowGrey);
        if (const float glow = i == selected_ ? glow_ : 0.0f; glow >= kMinAlpha) {
            DrawTextGlow(context, *image, centre, scale, glow);
        }
        const float grey = item.enabled ? (i == selected_ ? kSelected : kPlain)
                                        : (i == selected_ ? kDisabledSelected : kDisabled);
        const std::array<float, 3> colour =
            item.look.colour.value_or(std::array{grey, grey, grey});
        DrawSprite(context, image->text, centre, {width * scale, height * scale, 0.0f},
                   {colour[0], colour[1], colour[2], 1.0f});
    }
    for (const auto& child : children_) child->DrawAt(context, from);
}

PhCheckBoxList::PhCheckBoxList(const Rco::Node& node, const LayoutTable& table)
    : PhMenuList(node, table) {
    SetPitch(table.Grid(kDefaultPitch));
    SetTextSize(table.Grid(kDefaultSize));
}

void PhCheckBoxList::AddCheckBox(std::u16string text) {
    AddItem(std::move(text));
    checks_.emplace_back();
    SetVisibleRows(count());
}

void PhCheckBoxList::SetCheck(int index, bool checked, bool animate) {
    if (index < 0 || index >= count() || checks_[index].checked == checked) return;
    checks_[index] = {checked, checked && animate ? 0.0f : kCheckMs};
}

// 0x3DDB18.
int PhCheckBoxList::Frame(int index) const {
    const Check& check = checks_[index];
    if (!check.checked) return 0;
    return std::min(static_cast<int>(check.ms / kCheckMs * kFrames), kFrames - 1);
}

float PhCheckBoxList::BoxWidth() {
    const auto box = DefaultTexture("tex_default_check");
    return box ? box->size.x : 0.0f;
}

float PhCheckBoxList::RowWidth() const {
    float width = 0.0f;
    for (int i = 0; i < count(); ++i) {
        if (const TextSprite* const words = Draw(text(i), text_size())) {
            width = std::max(width, words->size.x);
        }
    }
    return width + BoxWidth();
}

// 0x3DE1C8.
void PhCheckBoxList::OnKeycode(const KeyEvent& event, const FrameClock& clock) {
    if (!event.pressed || count() == 0) return;
    if (event.code == Keycode::Decide) {
        if (event.repeat || !enabled(selected())) return;
        SetCheck(selected(), !GetCheck(selected()), true);
        if (on_check) on_check(selected());
        return;
    }
    if (event.code == Keycode::Up && selected() == 0) {
        if (on_leave_up) on_leave_up();
    } else if (event.code == Keycode::Down && selected() == count() - 1) {
        if (on_leave_down) on_leave_down();
    } else {
        PhMenuList::OnKeycode(event, clock);
    }
}

void PhCheckBoxList::Update(const FrameClock& clock) {
    PhMenuList::Update(clock);
    for (Check& check : checks_) {
        check.ms = std::min(check.ms + clock.GetFrameTime() * 1000.0f, kCheckMs);
    }
}

// The words start at the list's position, and the box ends there: 0x3DD84C.
void PhCheckBoxList::DrawAt(DrawContext& context, const Vec3& at) const {
    PhMenuList::DrawAt(context, at);
    const auto box = DefaultTexture("tex_default_check");
    if (!box) return;
    const LayoutTable& table = LayoutTable::Current();
    constexpr float kFrame = 1.0f / kFrames;
    const Vec3 size{box->size.x, box->size.y * kFrame, 0.0f};
    for (int i = 0; i < count(); ++i) {
        const float top = static_cast<float>(Frame(i)) * kFrame;
        DrawSprite(context, box->id,
                   {at.x + position().x + table.Grid(kBoxX) - size.x * 0.5f,
                    at.y + position().y + RowY(i) + table.Grid(kBoxY), at.z + position().z},
                   size, {1.0f, 1.0f, 1.0f, 1.0f}, {0.0f, top, 1.0f, top + kFrame});
    }
}

}  // namespace paf
