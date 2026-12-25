#include "paf/controls.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace paf {
namespace {

constexpr float kPulseMs = 600.0f;  // of the focus image, one way
// Layout ids of a button: how far its words are above its middle, and how far the
// glow reaches past them. 0x3E573C and 0x3E4CE8.
constexpr std::uint32_t kTextY = 0xE4, kGlowX = 0xE5, kGlowY = 0xE6;
constexpr std::uint32_t kTextSize = 0x14;
constexpr std::uint32_t kShadowX = 0xE9, kShadowY = 0xEA;  // 0x3E77CC
constexpr std::uint32_t kFieldY = 0xFF;  // 0x3E95DC
constexpr float kFieldMargin = 0.5f;     // of the text size, on both sides together
// 0x396A0C.
constexpr float kCaretWidth = 2.0f, kCaretExtra = 4.0f, kCaretFrames = 30.0f;

PhEditBox* g_editing = nullptr;
PhEditBox::Panel* g_panel = nullptr;
void (*g_load_panel)() = nullptr;

// The second half of a character outside the first 65536.
bool IsLowHalf(char16_t c) { return c >= 0xDC00 && c < 0xE000; }

bool IsArrow(Keycode code) { return code >= Keycode::Up && code <= Keycode::Right; }

// A white pixel for the caret.
std::optional<gfx::TextureId> White() {
    static const auto texture = CreateTexture({1, 1, 1, {0xFF, 0xFF, 0xFF, 0xFF}});
    return texture;
}

}  // namespace

std::optional<View::LoadedTexture> DefaultTexture(std::string_view name) {
    View* const system = View::Find("system_plugin");
    return system ? system->Texture(name) : std::nullopt;
}

void PhControl::OnFocusIn() {
    pulse_ms_ = 0.0f;
    if (on_focus_in) on_focus_in();
}

void PhControl::OnFocusOut() {
    if (on_focus_out) on_focus_out();
}

void PhControl::Update(const FrameClock& clock) {
    alpha.Update(clock);
    pulse_ms_ += clock.GetFrameTime() * 1000.0f;
    const float at = std::fmod(pulse_ms_ / kPulseMs, 2.0f);
    pulse_ = at > 1.0f ? 2.0f - at : at;
    UpdateChildren(clock);
}

void PhControl::OnKeycode(const KeyEvent& event, const FrameClock&) {
    if (!event.pressed) return;
    if (event.code == Keycode::Decide) {
        if (event.repeat) return;
        View::PlayDefaultSound(DefaultSound::ControlPush);
        if (on_push) on_push(event.repeat);
    } else if (IsArrow(event.code)) {
        if (const auto move = on_move.find(event.code); move != on_move.end()) {
            // The handler may delete this.
            const auto call = move->second;
            call();
        } else if (on_leave) {
            on_leave(event.code);
        }
    }
}

PhButton::PhButton(const Rco::Node& node, const LayoutTable& table)
    : PhControl(node, table), text_(node.name + "_text") {
    text_.SetSize(table.Grid(kTextSize));
    text_.SetPosition({0.0f, table.Grid(kTextY), 0.0f});
    text_.SetShadow(kTextShadow, kTextShadowGrey);
}

PhButton::PhButton(std::string name) : PhControl(std::move(name)), text_(this->name() + "_text") {
    const LayoutTable& table = LayoutTable::Current();
    text_.SetSize(table.Grid(kTextSize));
    text_.SetPosition({0.0f, table.Grid(kTextY), 0.0f});
    text_.SetShadow(kTextShadow, kTextShadowGrey);
}

void PhButton::Update(const FrameClock& clock) {
    PhControl::Update(clock);
    text_.Update(clock);
}

void PhButton::DrawAt(DrawContext& context, const Vec3& at) const {
    const float above = std::exchange(context.alpha, context.alpha * alpha.value());
    const Vec3 from{at.x + position().x, at.y + position().y, at.z + position().z};
    const bool lit = (lit_ || focused()) && pulse() * context.alpha >= kMinAlpha;
    const auto draw = [&](const View::LoadedTexture& texture, float opacity) {
        DrawParts(context, texture.id, texture.size, parts_, from,
                  size_.x > 0.0f ? size_ : texture.size, {1.0f, 1.0f, 1.0f, opacity});
    };
    // 0x3E863C. The shadow is never cut.
    if (shadow_) {
        const LayoutTable& table = LayoutTable::Current();
        DrawSoftened(context, shadow_->id,
                     {from.x + table.Grid(kShadowX), from.y + table.Grid(kShadowY), from.z},
                     size_.x > 0.0f ? size_ : shadow_->size, {1.0f, 1.0f, 1.0f, 1.0f});
    }
    if (texture_) draw(*texture_, 1.0f);
    if (focus_ && lit) draw(*focus_, pulse());
    // 0x3E403C.
    if (!focus_ && lit) {
        if (const auto glow = DefaultTexture("tex_default_text_focus")) {
            const LayoutTable& table = LayoutTable::Current();
            const Vec3& words = text_.extent();
            DrawParts(context, glow->id, glow->size, {.x = true}, from,
                      {words.x + 2.0f * table.Grid(kGlowX), words.y + 2.0f * table.Grid(kGlowY),
                       0.0f},
                      {1.0f, 1.0f, 1.0f, pulse()});
        }
    }
    text_.DrawAt(context, from);
    context.alpha = above;
}

PhEditBox::PhEditBox(const Rco::Node& node, const LayoutTable& table)
    : PhControl(node, table), text_(node, table), before_caret_(node, table) {
    text_.SetWrap(false);
    before_caret_.SetWrap(false);
    text_.SetPosition({});
}

PhEditBox::~PhEditBox() {
    if (g_editing == this) g_editing = nullptr;
}

PhEditBox* PhEditBox::Editing() { return g_editing; }

void PhEditBox::SetPanel(Panel* panel) { g_panel = panel; }
void PhEditBox::SetPanelLoader(void (*load)()) { g_load_panel = load; }

float PhEditBox::height() const { return text_.box().y > 0.0f ? text_.box().y : text_.size(); }

void PhEditBox::Show() {
    caret_frames_ = 0.0f;
    if (g_editing == this && !title_.empty()) return;
    text_.SetText(shown());
    before_caret_.SetText(shown().substr(0, caret_));
}

std::u16string PhEditBox::shown() const {
    return hidden_ ? std::u16string(value_.size(), u'*') : value_;
}

bool PhEditBox::caret_shown() const { return g_editing == this && caret_frames_ < kCaretFrames; }

void PhEditBox::SetText(std::u16string text) {
    value_ = std::move(text);
    if (limit_ != 0 && value_.size() > limit_) value_.resize(limit_);
    caret_ = value_.size();
    Show();
}

void PhEditBox::SetHidden(bool hidden) {
    hidden_ = hidden;
    Show();
}

void PhEditBox::BeginEdit() {
    if (g_editing) return;
    g_editing = this;
    before_ = value_;
    caret_ = value_.size();
    Show();
    if (g_load_panel) g_load_panel();
}

void PhEditBox::EndEdit(bool keep) {
    if (g_editing != this) return;
    g_editing = nullptr;
    if (keep) {
        Show();
    } else {
        SetText(before_);
    }
    // It may close the page.
    if (const auto call = on_edit_end) call(keep);
}

void PhEditBox::OnCharacter(char16_t character) {
    if (g_editing != this || (g_panel && g_panel->OnCharacter(character))) return;
    switch (character) {
        case 8: Backspace(); return;
        case 13: return EndEdit(true);
        case 27: return EndEdit(false);
        default: Insert(character);
    }
}

bool PhEditBox::Insert(char16_t character) {
    if (character < 32 || character == 127 || (limit_ != 0 && value_.size() >= limit_)) return false;
    value_.insert(caret_++, 1, character);
    Show();
    return true;
}

bool PhEditBox::Backspace() {
    const std::size_t end = caret_;
    if (!MoveCaret(-1)) return false;
    value_.erase(caret_, end - caret_);
    Show();
    return true;
}

bool PhEditBox::DeleteAll() {
    if (value_.empty()) return false;
    SetText({});
    return true;
}

bool PhEditBox::MoveCaret(int by) {
    if (by < 0 ? caret_ == 0 : caret_ >= value_.size()) return false;
    // Over both halves of a character that has two.
    do {
        caret_ = by < 0 ? caret_ - 1 : caret_ + 1;
    } while (caret_ > 0 && caret_ < value_.size() && IsLowHalf(value_[caret_]));
    Show();
    return true;
}

void PhEditBox::OnKeycode(const KeyEvent& event, const FrameClock& clock) {
    if (g_editing != this) return PhControl::OnKeycode(event, clock);
    if (g_panel) return g_panel->OnButton(event);
    if (!event.pressed || event.repeat) return;
    if (event.code == Keycode::Decide || event.code == Keycode::Start) EndEdit(true);
    if (event.code == Keycode::Cancel) EndEdit(false);
}

void PhEditBox::Update(const FrameClock& clock) {
    PhControl::Update(clock);
    text_.Update(clock);
    caret_frames_ = std::fmod(caret_frames_ + clock.elapsed_frames(), 2.0f * kCaretFrames);
}

// 0x3E95DC.
void PhEditBox::DrawAt(DrawContext& context, const Vec3& at) const {
    const float above = std::exchange(context.alpha, context.alpha * alpha.value());
    const Vec3 from{at.x + position().x, at.y + position().y, at.z + position().z};
    const float margin = text_.size() * kFieldMargin;
    const int side = text_.anchor() & 0x0F, end = text_.anchor() & 0xF0;
    corner_ = {from.x - (side == anchor::Left    ? 0.0f
                         : side == anchor::Right ? text_.box().x
                                                 : text_.box().x * 0.5f),
               from.y + (end == anchor::Top      ? 0.0f
                         : end == anchor::Bottom ? height()
                                                 : height() * 0.5f),
               from.z};
    const Vec3 size{text_.box().x + margin, height() + margin, 0.0f};
    const Vec3 centre{corner_.x + text_.box().x * 0.5f,
                      corner_.y - height() * 0.5f + LayoutTable::Current().Grid(kFieldY), from.z};
    const std::array white{1.0f, 1.0f, 1.0f, 1.0f};
    constexpr Parts kBoth{.x = true, .y = true};
    if (const auto field = DefaultTexture("tex_default_text_field")) {
        DrawParts(context, field->id, field->size, kBoth, centre, size, white);
    }
    const bool editing = g_editing == this;
    if (focused() && !editing && pulse() * context.alpha >= kMinAlpha) {
        if (const auto focus = DefaultTexture("tex_default_text_field_focus")) {
            DrawParts(context, focus->id, focus->size, kBoth, centre, size,
                      {1.0f, 1.0f, 1.0f, pulse()});
        }
    }
    text_.DrawAt(context, from);
    if (caret_shown() && title_.empty()) {
        if (const auto dot = White()) {
            const float x = corner_.x + before_caret_.extent().x - 1.0f;
            DrawSprite(context, *dot, {x, centre.y, from.z},
                       {kCaretWidth, text_.size() + kCaretExtra, 0.0f}, white);
        }
    }
    context.alpha = above;
}

}  // namespace paf
