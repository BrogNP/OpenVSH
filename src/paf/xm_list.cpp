#include "paf/xm_list.h"

#include "paf/log.h"

#include <algorithm>
#include <tuple>
#include <utility>

namespace paf {
namespace {

// Layout ids for the texts, by number: 0x3FD29C, then 0x3FADEC for the value and
// sysconf_plugin's 0xA7E30 for the explanation.
constexpr std::uint32_t kTextSize[] = {0x12, 0x17, 0x16, 0x16};
constexpr std::uint32_t kTitleY = 0x59;
constexpr std::uint32_t kDescriptionY = 0x4F;  // downwards
constexpr std::uint32_t kTitleWidth = 0x2D;
constexpr std::uint16_t kAnchor[] = {anchor::Left | anchor::Middle, anchor::Left | anchor::Top,
                                     anchor::Left | anchor::Middle, anchor::Left | anchor::Top};
constexpr float kLineSpacing[] = {1.0f, 3.0f, 1.0f, 3.0f};
// Rows of type 2.
constexpr std::uint32_t kValueRowTitleX = 0x1A;
constexpr std::uint32_t kValueX = 0x5B;
constexpr std::uint32_t kExplanationWidth = 0x3E;

// 0x400DA8.
constexpr float kUnfocusedScale = 0.42f;
constexpr float kUnfocusedTextAlpha = 0.45f;

constexpr float kMinTextAlpha = 0.03f;  // 0x68E6FC

// Of an icon's shadow. The offset does not grow with the icon. 0x3F6A80.
constexpr float kShadowX = 3.0f, kShadowY = -3.0f, kShadowGrey = 0.9f;

// The rectangle of the glow: 0x3943A4 and 0x3953D4.
constexpr float kGlowMargin = 47.0f;  // wider and taller than the text's image
constexpr float kGlowInset = 1.5f;    // cut from each side of the texture

// 0x3B1E08 and 0x3B2094 always change the focus over this time.
constexpr float kFocusMs = 200.0f;

// 0x3B6E7C.
constexpr float kFirstScrollMs = 200.0f;
constexpr float kSlowRepeatMs = 64.0f;
constexpr float kFastestRepeatMs = 18.0f;
constexpr int kMaxRepeats = 0x1067;

float Mix(float a, float b, float t) { return a * (1.0f - t) + b * t; }

float ToByteAndBack(float value) {
    return static_cast<float>(static_cast<int>(value * 255.0f)) / 255.0f;
}

// Rows are made again each time they scroll into view, but textures are never
// freed, so each text is only drawn once.
const std::vector<PhXmItem::Line>& DrawText(std::u16string_view text, const TextStyle& style,
                                            bool with_glow) {
    static std::map<std::tuple<float, int, float, float, bool, std::u16string>,
                    std::vector<PhXmItem::Line>>
        drawn;
    const auto [entry, is_new] =
        drawn.try_emplace({style.size, style.anchor, style.wrap_width, style.line_spacing,
                           with_glow, std::u16string(text)});
    PhFont* const font = PhFont::Current();
    if (!is_new || !font) return entry->second;
    const auto images = font->DrawLines(text, style);
    if (!images) {
        Log("list row: {}", images.error());
        return entry->second;
    }
    for (const TextImage& line : *images) {
        const auto texture = CreateTexture(line.image);
        if (!texture) continue;
        entry->second.push_back({*texture, line.centre,
                                 {static_cast<float>(line.image.width),
                                  static_cast<float>(line.image.height), 0.0f},
                                 with_glow ? CreateTexture(MakeTextGlow(line.image))
                                           : std::nullopt});
    }
    return entry->second;
}

}  // namespace

PhXmItem::PhXmItem(const LayoutTable& table, int type)
    : text_y_{table.Grid(kTitleY), -table.Grid(kDescriptionY), 0.0f, -table.Grid(kDescriptionY)},
      // Titles stay on one line; the layout gives the description the title's width.
      text_width_{0.0f, table.Grid(kTitleWidth), 0.0f, table.Grid(kExplanationWidth)} {
    for (std::size_t i = 0; i < kTexts; ++i) text_size_[i] = table.Grid(kTextSize[i]);
    if (type == 2) {
        const float x = table.Grid(kValueRowTitleX);
        text_x_ = {x, x, table.Grid(kValueX), x};
    }
    now_ = Target();
}

void PhXmItem::SetText(Text which, std::u16string_view text) {
    const int i = static_cast<int>(which);
    lines_[i] = DrawText(text,
                         {.size = text_size_[i],
                          .anchor = kAnchor[i],
                          .wrap_width = text_width_[i],
                          .line_spacing = kLineSpacing[i]},
                         which == Text::Title);
}

float PhXmItem::TextWidth(Text which) const {
    float width = 0.0f;
    for (const Line& line : lines_[static_cast<int>(which)]) {
        width = std::max(width, line.centre.x + line.size.x / 2);
    }
    return width;
}

void PhXmItem::SetUnfocusedAlpha(Text which, float alpha) {
    unfocused_alpha_[static_cast<int>(which)] = alpha;
    if (!timer_) now_ = Target();
}

void PhXmItem::SetFocusedAlpha(Text which, float alpha) {
    focused_alpha_[static_cast<int>(which)] = alpha;
    if (!timer_) now_ = Target();
}

PhXmItem::State PhXmItem::Target() const {
    State state{1.0f, focused_ ? focused_alpha_ : std::array{1.0f, 1.0f, 1.0f, 1.0f}};
    if (focused_) return state;
    state.scale = kUnfocusedScale;
    for (const Text which : {Text::Title, Text::Description, Text::Value}) {
        const auto i = static_cast<std::size_t>(which);
        state.text[i] = kUnfocusedTextAlpha * unfocused_alpha_[i];
    }
    return state;
}

void PhXmItem::SetFocused(bool focused, float duration_ms, const FrameClock& clock) {
    focused_ = focused;
    if (duration_ms <= 0.0f) {
        now_ = Target();
        timer_.reset();
        return;
    }
    from_ = now_;
    timer_.emplace(clock, duration_ms, 0.0f, Curve::Damp);
}

// The firmware runs a cross-fade of twice this time whose first half brings in
// the new image (0x3F5B40). Its second half only removes a loading image.
void PhXmItem::FadeInIcon(float duration_ms, const FrameClock& clock) {
    icon_alpha_ = 0.0f;
    icon_timer_.emplace(clock, duration_ms * 2.0f, 0.0f, Curve::Linear);
}

void PhXmItem::SetExtra(const std::string& name, const Extra& extra, float fade_ms, float delay_ms,
                        const FrameClock& clock) {
    const auto [entry, is_new] = extras_.try_emplace(name);
    ExtraState& state = entry->second;
    state.extra = extra;
    state.lines.clear();
    if (!extra.text.empty()) {
        const TextStyle style{.size = extra.text_size, .anchor = extra.anchor,
                              .wrap_width = extra.wrap_width};
        state.lines = DrawText(extra.text, style, false);
    }
    if (!is_new) return;
    state.fade_ms = fade_ms;
    state.wait_ms = delay_ms;
    if (delay_ms <= 0.0f) state.alpha.MoveTo(1.0f, fade_ms, clock, Curve::Linear);
}

void PhXmItem::FadeExtra(const std::string& name, float alpha, float ms, const FrameClock& clock) {
    const auto found = extras_.find(name);
    if (found == extras_.end()) return;
    found->second.wait_ms = 0.0f;
    found->second.alpha.MoveTo(alpha, ms, clock, Curve::Linear);
}

void PhXmItem::BlinkStart(const FrameClock& clock) {
    glow_ = 0.0f;
    glow_timer_.emplace(clock, kGlowMs, 0.0f, Curve::Linear, Repeat::PingPong);
}

void PhXmItem::BlinkEnd() {
    glow_ = 0.0f;
    glow_timer_.reset();
}

void PhXmItem::Update(const FrameClock& clock) {
    position.Update(clock);
    label_alpha_.Update(clock);
    icon_offset_.Update(clock);
    for (auto& [name, state] : extras_) {
        if (state.wait_ms > 0.0f) {
            state.wait_ms -= clock.GetFrameTime() * 1000.0f;
            if (state.wait_ms <= 0.0f) {
                state.alpha.MoveTo(1.0f, state.fade_ms, clock, Curve::Linear);
            }
        }
        state.alpha.Update(clock);
    }
    if (timer_) {
        const float t = timer_->Step(clock);
        const State to = Target();
        if (timer_->state() == PhTimer::State::Done) {
            now_ = to;
            timer_.reset();
        } else {
            now_.scale = Mix(from_.scale, to.scale, t);
            for (std::size_t i = 0; i < kTexts; ++i) {
                now_.text[i] = Mix(from_.text[i], to.text[i], t);
            }
        }
    }
    if (glow_timer_) glow_ = glow_timer_->Step(clock) * kGlowRange + kGlowDimmest;
    if (icon_timer_) {
        icon_alpha_ = std::min(icon_timer_->Step(clock) * 2.0f, 1.0f);
        if (icon_timer_->state() == PhTimer::State::Done) {
            icon_alpha_ = 1.0f;
            icon_timer_.reset();
        }
    }
}

void PhXmItem::Draw(DrawContext& context, const Vec3& at, float alpha,
                    const TextAlphas& texts) const {
    // Stored as a byte when set (0x36EE64) and again when drawn (0x36DF30).
    const float icon_alpha = ToByteAndBack(ToByteAndBack(icon_alpha_) * alpha);
    const Vec3& offset = icon_offset_.value();
    const Vec3 icon{at.x + offset.x, at.y + offset.y, at.z + offset.z};
    if (icon_alpha > 0.0f) {
        if (shadow_) {
            DrawSubtracted(context, *shadow_, {icon.x + kShadowX, icon.y + kShadowY, icon.z},
                           IconSize(), kShadowGrey * icon_alpha, {0.0f, 0.0f, 1.0f, 1.0f});
        }
        if (custom_) {
            custom_->Draw(context, icon, IconSize(), icon_alpha);
        } else if (texture_) {
            DrawSprite(context, *texture_, icon, IconSize(), {1.0f, 1.0f, 1.0f, icon_alpha});
        }
    }
    if (const float shown = ToByteAndBack(alpha); badge_ && shown > 0.0f) {
        const Vec3& size = badge_->second;
        DrawSprite(context, badge_->first, icon,
                   {size.x * now_.scale, size.y * now_.scale, 0.0f}, {1.0f, 1.0f, 1.0f, shown});
    }
    for (std::size_t i = 0; i < lines_.size(); ++i) {
        const float text_alpha = ToByteAndBack(ToByteAndBack(now_.text[i]) * alpha * texts[i] *
                                               label_alpha_.value());
        if (text_alpha < kMinTextAlpha) continue;
        for (const Line& line : lines_[i]) {
            const Vec3 centre{at.x + text_x_[i] + line.centre.x, at.y + text_y_[i] + line.centre.y,
                              at.z};
            // 0x395B68.
            if (const float glow = glow_ * text_alpha; line.glow && glow >= kMinTextAlpha) {
                const Vec3 size{line.size.x + kGlowMargin, line.size.y + kGlowMargin, 0.0f};
                const float inset = kGlowInset / size.x;
                DrawSprite(context, *line.glow, centre, size, {1.0f, 1.0f, 1.0f, glow},
                           {inset, 0.0f, 1.0f - 2.0f * inset, 1.0f});
            }
            DrawSprite(context, line.texture, centre, line.size, {1.0f, 1.0f, 1.0f, text_alpha});
        }
    }
    const auto description = static_cast<std::size_t>(Text::Description);
    for (const auto& [name, state] : extras_) {
        DrawExtra(context, state, state.extra.to == Extra::To::Icon ? icon : at, alpha,
                  now_.text[description] * texts[description] * label_alpha_.value());
    }
}

void PhXmItem::DrawExtra(DrawContext& context, const ExtraState& state, const Vec3& at,
                         float alpha, float description) const {
    const Extra& extra = state.extra;
    alpha *= state.alpha.value() * extra.colour[3];
    float scale = 1.0f;
    Vec3 from = at;
    if (extra.to == Extra::To::Icon) {
        alpha *= icon_alpha_;
        scale = now_.scale;
    } else if (extra.to == Extra::To::Description) {
        alpha *= description;
        from.x += text_x_[1];
        from.y += text_y_[1];
    }
    from.x += extra.offset.x * scale;
    from.y += extra.offset.y * scale;
    if (alpha < kMinAlpha) return;
    const std::array<float, 4> colour{extra.colour[0], extra.colour[1], extra.colour[2], alpha};
    if (extra.texture) {
        const Vec3 size{extra.size.x * scale, extra.size.y * scale, 0.0f};
        if (extra.parts) {
            DrawParts(context, *extra.texture, *extra.parts, {.x = true}, from, size, colour);
        } else {
            DrawSprite(context, *extra.texture, from, size, colour);
        }
    }
    for (const Line& line : state.lines) {
        DrawSprite(context, line.texture,
                   {from.x + line.centre.x * scale, from.y + line.centre.y * scale, from.z},
                   {line.size.x * scale, line.size.y * scale, 0.0f}, colour);
    }
}

void PhXmList::SetItemType(int type) {
    type_ = type == 1 || type == 2 ? type : 0;
    const auto i = static_cast<std::uint32_t>(type_);
    pitch_ = table_->Grid(0x67 + i);
    gap_above_ = table_->Grid(0x73 + i);
    gap_below_ = table_->Grid(0x7F + i);
    rows_above_ = static_cast<int>(table_->Grid(0x8E + i));
    rows_below_ = static_cast<int>(table_->Grid(0x92 + i));
}

// Where a row sits relative to the origin while current_ is focused.
float PhXmList::RestingY(int index) const {
    const float y = -pitch_ * static_cast<float>(index);
    return index < current_ ? y + gap_above_ : index > current_ ? y - gap_below_ : y;
}

PhXmItem& PhXmList::Create(int index, const FrameClock& clock) {
    items_.erase(index);
    PhXmItem& item = items_.try_emplace(index, *table_, type_).first->second;
    if (on_create_item) on_create_item(item, index);
    item.SetFocused(false, 0.0f, clock);
    item.position.Set({0.0f, RestingY(index), 0.0f});
    return item;
}

void PhXmList::Recycle(const FrameClock& clock) {
    const int first = std::max(current_ - rows_above_, 0);
    const int last = std::min(current_ + rows_below_, count_ - 1);
    std::erase_if(items_, [&](const auto& item) {
        return item.first < first || item.first > last;
    });
    for (int i = first; i <= last; ++i) {
        if (!items_.contains(i)) Create(i, clock);
    }
}

void PhXmList::Place(float duration_ms, const FrameClock& clock) {
    const auto move = [&](AnimatedPosition& position, float y) {
        if (duration_ms > 0.0f) {
            position.MoveTo({0.0f, y, 0.0f}, duration_ms, clock);
        } else {
            position.Set({0.0f, y, 0.0f});
        }
    };
    move(origin_, pitch_ * static_cast<float>(current_));
    for (auto& [index, item] : items_) {
        move(item.position, RestingY(index));
        item.SetFocused(index == current_, duration_ms, clock);
        if (has_focus_ && index == current_) {
            item.BlinkStart(clock);
        } else {
            item.BlinkEnd();
        }
    }
}

void PhXmList::SetItemNum(int count, int current, const FrameClock& clock) {
    count_ = std::max(count, 0);
    current_ = std::clamp(current, 0, std::max(count_ - 1, 0));
    items_.clear();
    Recycle(clock);
    Place(0.0f, clock);
}

void PhXmList::InsertItem(int index, float duration_ms, const FrameClock& clock) {
    if (index < 0 || index > count_) return;
    // A row added at or above the focus pushes the focused one down.
    const bool above = count_ > 0 && index <= current_;
    if (count_ == 0) origin_.Set({});
    ++count_;
    if (above) ++current_;
    std::map<int, PhXmItem> shifted;
    while (!items_.empty()) {
        auto node = items_.extract(items_.begin());
        if (node.key() >= index) ++node.key();
        shifted.insert(std::move(node));
    }
    items_ = std::move(shifted);
    Recycle(clock);
    if (const auto found = items_.find(index); above && found != items_.end()) {
        // The origin has yet to move, so the new row starts where it will look
        // right already.
        const float ahead = pitch_ * static_cast<float>(current_) - origin_.value().y;
        found->second.position.Set({0.0f, RestingY(index) + ahead, 0.0f});
    }
    Place(duration_ms, clock);
}

void PhXmList::Scroll(int step, float duration_ms, const FrameClock& clock) {
    const int previous = current_;
    current_ += step;
    if (const auto old = items_.find(previous); old != items_.end()) {
        old->second.SetFocused(false, kFocusMs, clock);
        old->second.BlinkEnd();
    }
    Recycle(clock);
    PhXmItem& now = items_.at(current_);
    now.SetFocused(true, kFocusMs, clock);
    if (has_focus_) now.BlinkStart(clock);
    // Only the two rows that trade places move relative to the origin.
    // 0x3AF45C and 0x3AF6A8.
    const auto move = [&](AnimatedPosition& position, float y) {
        if (duration_ms > 0.0f) {
            position.MoveTo({0.0f, y, 0.0f}, duration_ms, clock);
        } else {
            position.Set({0.0f, y, 0.0f});
        }
    };
    move(origin_, pitch_ * static_cast<float>(current_));
    move(now.position, RestingY(current_));
    if (const auto old = items_.find(previous); old != items_.end()) {
        move(old->second.position, RestingY(previous));
    }
    if (on_focus_change) on_focus_change(current_, previous);
}

bool PhXmList::ScrollPrevious(float duration_ms, const FrameClock& clock) {
    if (current_ <= 0) return false;
    Scroll(-1, duration_ms, clock);
    return true;
}

bool PhXmList::ScrollNext(float duration_ms, const FrameClock& clock) {
    if (current_ >= count_ - 1) return false;
    Scroll(1, duration_ms, clock);
    return true;
}

void PhXmList::OnKeycode(const KeyEvent& event, const FrameClock& clock) {
    KeyRepeat* const keys = KeyRepeat::Current();
    const bool vertical = event.code == Keycode::Up || event.code == Keycode::Down;
    if (!event.pressed || !vertical) {
        // Letting go of Up or Down, or pressing anything else, ends the run.
        if (event.pressed ? !event.repeat : vertical) {
            repeats_ = 0;
            if (keys) keys->Set(KeyRepeat::kDefaultDelayMs, KeyRepeat::kDefaultIntervalMs);
        }
        if (event.pressed && event.code == Keycode::Decide && count_ > 0) {
            if (!event.repeat && on_push_sound) on_push_sound();
            if (on_push) on_push(event.repeat);
        }
        if (event.pressed && !event.repeat) {
            // Either may end the list.
            if (event.code == Keycode::ContextMenu && on_menu) return on_menu();
            if (event.code == Keycode::Cancel && on_cancel) return on_cancel();
        }
        return;
    }
    const bool down = event.code == Keycode::Down;
    if (down ? current_ < count_ - 1 : current_ > 0) {
        if (on_scroll) on_scroll();
    }
    // Rows pass faster the longer the button is held.
    int step = repeats_ / 10 + 1;
    float duration = 1420.0f / (static_cast<float>(repeats_ % 10) * 0.1f +
                                static_cast<float>(step) + 3.75f);
    const float interval = duration * 0.3f;
    if (!event.repeat || repeats_ == 0) {
        if (keys) keys->Set(KeyRepeat::kDefaultDelayMs, kSlowRepeatMs);
        duration = kFirstScrollMs;
    }
    if (interval < kSlowRepeatMs && keys) {
        keys->Set(KeyRepeat::kDefaultDelayMs, std::max(interval, kFastestRepeatMs));
    }
    const auto scroll = [&](float ms) {
        return down ? ScrollNext(ms, clock) : ScrollPrevious(ms, clock);
    };
    if (step > 60) {
        for (int i = 0; i < step / 60 - 3; ++i) scroll(0.0f);
        step = 20;
    }
    scroll(duration);
    if (repeats_ <= kMaxRepeats) repeats_ += step;
}

void PhXmList::FocusIn(const FrameClock& clock) {
    has_focus_ = true;
    if (const auto now = items_.find(current_); now != items_.end()) now->second.BlinkStart(clock);
}

void PhXmList::FocusOut() {
    has_focus_ = false;
    if (const auto now = items_.find(current_); now != items_.end()) now->second.BlinkEnd();
}

void PhXmList::SetShown(bool shown, float duration_ms, const FrameClock& clock, Curve curve) {
    alpha_.MoveTo(shown ? 1.0f : 0.0f, duration_ms, clock, curve);
}

void PhXmList::SetFocusItemAlpha(float alpha, float duration_ms, const FrameClock& clock) {
    focus_item_alpha_.MoveTo(alpha, duration_ms, clock);
}

void PhXmList::SetOtherItemAlpha(float alpha, float duration_ms, const FrameClock& clock) {
    other_item_alpha_.MoveTo(alpha, duration_ms, clock);
}

void PhXmList::SetLabelAlpha(float alpha, float duration_ms, const FrameClock& clock) {
    label_alpha_.MoveTo(alpha, duration_ms, clock);
}

void PhXmList::SetOtherLabelAlpha(float alpha, float duration_ms, const FrameClock& clock) {
    other_label_alpha_.MoveTo(alpha, duration_ms, clock);
}

void PhXmList::SetValueLabelAlpha(float alpha, float duration_ms, const FrameClock& clock) {
    value_label_alpha_.MoveTo(alpha, duration_ms, clock);
}

PhXmItem::TextAlphas PhXmList::TextAlphas(int index) const {
    const float all = LabelAlpha();
    return {all * (index == current_ ? 1.0f : other_label_alpha_.value()), all,
            all * value_label_alpha_.value(), 1.0f};
}

void PhXmList::MoveOtherItems(float x, float z, float duration_ms, const FrameClock& clock) {
    for (auto& [index, item] : items_) {
        if (index != current_) item.position.MoveTo({x, RestingY(index), z}, duration_ms, clock);
    }
}

void PhXmList::Update(const FrameClock& clock) {
    origin_.Update(clock);
    for (auto& [index, item] : items_) item.Update(clock);
    for (AnimatedValue* value : {&alpha_, &focus_item_alpha_, &other_item_alpha_, &label_alpha_,
                                 &other_label_alpha_, &value_label_alpha_}) {
        value->Update(clock);
    }
    UpdateChildren(clock);
}

const PhXmItem* PhXmList::item(int index) const {
    const auto found = items_.find(index);
    return found == items_.end() ? nullptr : &found->second;
}

PhXmItem* PhXmList::item(int index) {
    const auto found = items_.find(index);
    return found == items_.end() ? nullptr : &found->second;
}

Vec3 PhXmList::ItemPosition(int index) const {
    const auto found = items_.find(index);
    Vec3 at = found == items_.end() ? Vec3{0.0f, RestingY(index), 0.0f}
                                    : found->second.position.value();
    at.y += origin_.value().y;
    return at;
}

void PhXmList::DrawAt(DrawContext& context, const Vec3& at) const {
    const Vec3 from{at.x + position().x, at.y + position().y, at.z + position().z};
    if (alpha() > 0.0f) {
        for (const auto& [index, item] : items_) {
            const Vec3 offset = ItemPosition(index);
            item.Draw(context, {from.x + offset.x, from.y + offset.y, from.z + offset.z},
                      alpha() * ItemAlpha(index), TextAlphas(index));
        }
    }
    for (const auto& child : children_) child->DrawAt(context, from);
}

}  // namespace paf
