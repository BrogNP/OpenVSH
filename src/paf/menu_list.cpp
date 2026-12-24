#include "paf/menu_list.h"

#include "paf/font.h"
#include "paf/log.h"

#include <map>
#include <utility>

namespace paf {
namespace {

// Where the node keeps the layout ids of the visible rows and the selected one.
constexpr std::size_t kVisibleRows = 0x70, kSelectedPos = 0x74;

constexpr float kScrollMs = 200.0f;  // 0x68F870

// Colours of the rows, 0x3DA0E0. Disabled rows are not done.
constexpr float kPlain = 0.9f, kSelected = 1.0f;

// PhWidget::SetFocusAnim, 0x399EAC.
constexpr float kFocusScale = 1.06f;
constexpr float kFocusMs = 100.0f;

// The rectangles of the blurred images: 0x3953D4, 0x39556C and 0x394ECC.
constexpr float kGlowMargin = 47.0f, kShadowMargin = 17.0f;
constexpr float kInset = 1.5f;
constexpr float kMinAlpha = 0.03f;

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

// Textures are never freed, so each text is only drawn once.
const PhMenuList::Image* PhMenuList::Draw(const std::u16string& text, float size) {
    static std::map<std::pair<float, std::u16string>, std::optional<Image>> drawn;
    const auto [entry, is_new] = drawn.try_emplace({size, text});
    PhFont* const font = PhFont::Current();
    if (is_new && font) {
        const auto lines =
            font->DrawLines(text, {.size = size, .anchor = anchor::Left | anchor::Baseline});
        if (!lines) {
            Log("menu row: {}", lines.error());
        } else if (!lines->empty()) {
            const TextImage& line = lines->front();
            if (const auto texture = CreateTexture(line.image)) {
                entry->second = Image{*texture, CreateTexture(MakeTextGlow(line.image)),
                                      CreateTexture(MakeTextShadow(line.image)), line.centre,
                                      {static_cast<float>(line.image.width),
                                       static_cast<float>(line.image.height), 0.0f}};
            }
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
        const Image* const image = Draw(item.text, text_size_);
        if (!image) continue;
        const float scale = item.scale.value();
        const float width = image->size.x, height = image->size.y;
        // Rows grow from the left edge of their image.
        const Vec3 centre{from.x + image->centre.x + width * 0.5f * (scale - 1.0f),
                          from.y + RowY(i) + image->centre.y, from.z};
        const auto blurred = [&](float margin) {
            return Vec3{(width + margin) * scale, (height + margin) * scale, 0.0f};
        };
        const auto region = [&](float margin) {
            const float inset = kInset / (width + margin);
            return std::array{inset, 0.0f, 1.0f - 2.0f * inset, 1.0f};
        };
        if (image->shadow) {
            // A row that has been selected keeps a longer shadow: the firmware sets
            // style 0x39 when it stops being so.
            const float x = item.was_selected ? 4.0f : 3.0f, y = item.was_selected ? -5.0f : -3.0f;
            DrawSubtracted(context, *image->shadow, {centre.x + x, centre.y + y, centre.z},
                           blurred(kShadowMargin), kShadowGrey, region(kShadowMargin));
        }
        if (const float glow = i == selected_ ? glow_ : 0.0f; image->glow && glow >= kMinAlpha) {
            DrawSprite(context, *image->glow, centre, blurred(kGlowMargin),
                       {1.0f, 1.0f, 1.0f, glow}, region(kGlowMargin));
        }
        const float grey = i == selected_ ? kSelected : kPlain;
        DrawSprite(context, image->text, centre, {width * scale, height * scale, 0.0f},
                   {grey, grey, grey, 1.0f});
    }
    for (const auto& child : children_) child->DrawAt(context, from);
}

}  // namespace paf
