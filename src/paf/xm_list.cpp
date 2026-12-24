#include "paf/xm_list.h"

#include "paf/log.h"

#include <algorithm>
#include <tuple>
#include <utility>

namespace paf {
namespace {

// Layout ids for the title and the description. 0x3FD29C.
constexpr std::uint32_t kTextSize[] = {0x12, 0x17};
constexpr std::uint32_t kTitleY = 0x59;
constexpr std::uint32_t kDescriptionY = 0x4F;  // downwards
constexpr std::uint32_t kTitleWidth = 0x2D;
constexpr std::uint16_t kAnchor[] = {anchor::Left | anchor::Middle, anchor::Left | anchor::Top};
constexpr float kLineSpacing[] = {1.0f, 3.0f};

// 0x400DA8.
constexpr float kUnfocusedScale = 0.42f;
constexpr float kUnfocusedTextAlpha = 0.45f;

constexpr float kMinTextAlpha = 0.03f;  // 0x68E6FC

// The glow: 0x39D8B4 for the pulse, 0x3943A4 and 0x3953D4 for the rectangle.
constexpr float kGlowMs = 600.0f;  // from dimmest to brightest
constexpr float kGlowDimmest = 0.30f;
constexpr float kGlowRange = 0.38f;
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
const std::vector<PhXmItem::Line>& DrawRowText(PhXmItem::Text which, std::u16string_view text,
                                            float size, float width) {
    static std::map<std::tuple<int, float, float, std::u16string>, std::vector<PhXmItem::Line>>
        drawn;
    const int i = static_cast<int>(which);
    const auto [entry, is_new] = drawn.try_emplace({i, size, width, std::u16string(text)});
    PhFont* const font = PhFont::Current();
    if (!is_new || !font) return entry->second;
    const auto images = font->DrawLines(text, {.size = size,
                                               .anchor = kAnchor[i],
                                               .wrap_width = width,
                                               .line_spacing = kLineSpacing[i]});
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
                                 which == PhXmItem::Text::Title
                                     ? CreateTexture(MakeTextGlow(line.image))
                                     : std::nullopt});
    }
    return entry->second;
}

}  // namespace

PhXmItem::PhXmItem(const LayoutTable& table)
    : title_width_(table.Grid(kTitleWidth)),
      text_y_{table.Grid(kTitleY), -table.Grid(kDescriptionY)},
      text_size_{table.Grid(kTextSize[0]), table.Grid(kTextSize[1])} {
    now_ = Target();
}

void PhXmItem::SetText(Text which, std::u16string_view text) {
    const int i = static_cast<int>(which);
    // Titles stay on one line; the layout gives both the title's width.
    lines_[i] = DrawRowText(which, text, text_size_[i],
                         which == Text::Description ? title_width_ : 0.0f);
}

void PhXmItem::SetUnfocusedAlpha(Text which, float alpha) {
    unfocused_alpha_[static_cast<int>(which)] = alpha;
    if (!timer_) now_ = Target();
}

PhXmItem::State PhXmItem::Target() const {
    if (focused_) return {1.0f, {1.0f, 1.0f}};
    return {kUnfocusedScale,
            {kUnfocusedTextAlpha * unfocused_alpha_[0], kUnfocusedTextAlpha * unfocused_alpha_[1]}};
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
    if (timer_) {
        const float t = timer_->Step(clock);
        const State to = Target();
        if (timer_->state() == PhTimer::State::Done) {
            now_ = to;
            timer_.reset();
        } else {
            now_ = {Mix(from_.scale, to.scale, t),
                    {Mix(from_.text[0], to.text[0], t), Mix(from_.text[1], to.text[1], t)}};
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

void PhXmItem::Draw(DrawContext& context, const Vec3& at, float alpha) const {
    // Stored as a byte when set (0x36EE64) and again when drawn (0x36DF30).
    const float icon_alpha = ToByteAndBack(ToByteAndBack(icon_alpha_) * alpha);
    if (icon_alpha > 0.0f) {
        if (custom_) {
            custom_->Draw(context, at, IconSize(), icon_alpha);
        } else if (texture_) {
            DrawSprite(context, *texture_, at, IconSize(), {1.0f, 1.0f, 1.0f, icon_alpha});
        }
    }
    for (std::size_t i = 0; i < lines_.size(); ++i) {
        const float text_alpha = ToByteAndBack(ToByteAndBack(now_.text[i]) * alpha);
        if (text_alpha < kMinTextAlpha) continue;
        for (const Line& line : lines_[i]) {
            const Vec3 centre{at.x + text_x_ + line.centre.x, at.y + text_y_[i] + line.centre.y,
                              0.0f};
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
}

void PhXmList::SetItemType(int type) {
    const std::uint32_t i = type == 1 ? 1 : 0;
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
    PhXmItem& item = items_.try_emplace(index, *table_).first->second;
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

void PhXmList::SetShown(bool shown, float duration_ms, const FrameClock& clock) {
    alpha_target_ = shown ? 1.0f : 0.0f;
    if (duration_ms <= 0.0f) {
        alpha_ = alpha_target_;
        alpha_timer_.reset();
        return;
    }
    alpha_from_ = alpha_;
    alpha_timer_.emplace(clock, duration_ms, 0.0f, Curve::Damp);
}

void PhXmList::Update(const FrameClock& clock) {
    origin_.Update(clock);
    for (auto& [index, item] : items_) item.Update(clock);
    if (!alpha_timer_) return;
    alpha_ = Mix(alpha_from_, alpha_target_, alpha_timer_->Step(clock));
    if (alpha_timer_->state() == PhTimer::State::Done) {
        alpha_ = alpha_target_;
        alpha_timer_.reset();
    }
}

const PhXmItem* PhXmList::item(int index) const {
    const auto found = items_.find(index);
    return found == items_.end() ? nullptr : &found->second;
}

Vec3 PhXmList::ItemPosition(int index) const {
    const auto found = items_.find(index);
    const float y = found == items_.end() ? RestingY(index) : found->second.position.value().y;
    return {0.0f, origin_.value().y + y, 0.0f};
}

void PhXmList::Draw(DrawContext& context, const Vec3& at) const {
    if (alpha_ <= 0.0f) return;
    for (const auto& [index, item] : items_) {
        const Vec3 offset = ItemPosition(index);
        item.Draw(context, {at.x + offset.x, at.y + offset.y, 0.0f}, alpha_);
    }
}

}  // namespace paf
