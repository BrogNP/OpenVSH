#pragma once

#include "paf/export.h"
#include "paf/key_repeat.h"
#include "paf/text.h"
#include "paf/view.h"
#include "paf/widget.h"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace paf {

// What takes the focus on a page of its own accord: buttons and edit boxes.
class PAF_API PhControl : public PhWidget {
public:
    using PhWidget::PhWidget;

    std::function<void(bool repeat)> on_push;
    std::function<void()> on_focus_in, on_focus_out;
    // What an arrow does, if the resource names an event for it.
    std::map<Keycode, std::function<void()>> on_move;
    // Asks for the nearest control in that direction. The view sets it.
    std::function<void(Keycode)> on_leave;

    void OnKeycode(const KeyEvent& event, const FrameClock& clock) override;
    void OnFocusIn() override;
    void OnFocusOut() override;
    void FadeTo(float target, float duration_ms, const FrameClock& clock, Curve curve) override {
        alpha.MoveTo(target, duration_ms, clock, curve);
    }
    void Update(const FrameClock& clock) override;

    bool focused() const { return Focused() == this; }
    AnimatedValue alpha{1.0f};

protected:
    // Of the focus image, which fades in and out all the time. 0x3E4CE8.
    float pulse() const { return pulse_; }

private:
    float pulse_ms_ = 0.0f;
    float pulse_ = 0.0f;
};

// Words that glow while they have the focus. vsh.elf: paf::PhButton, drawn by the
// appearance whose vtable is at 0x6C8F98.
class PAF_API PhButton : public PhControl {
public:
    PhButton(const Rco::Node& node, const LayoutTable& table);
    explicit PhButton(std::string name);

    void SetText(std::u16string text) { text_.SetText(std::move(text)); }
    const PhText& text() const { return text_; }
    // Shows the glow although something else has the focus, such as a dialog.
    void SetLit(bool lit) { lit_ = lit; }
    // An image instead of words.
    void SetTexture(const View::LoadedTexture& texture) { texture_ = texture; }

    void Update(const FrameClock& clock) override;
    void DrawAt(DrawContext& context, const Vec3& at) const override;

private:
    PhText text_;
    std::optional<View::LoadedTexture> texture_;
    bool lit_ = false;
};

// A field for one line of text. The words are typed on a keyboard, or on the panel of
// the on-screen keyboard. vsh.elf: paf::PhEditBox (0x81F), drawn at 0x3E95DC.
class PAF_API PhEditBox : public PhControl {
public:
    PhEditBox(const Rco::Node& node, const LayoutTable& table);
    ~PhEditBox() override;

    void SetText(std::u16string text);
    const std::u16string& text() const { return value_; }
    // At most this many characters.
    void SetLimit(std::size_t limit) { limit_ = limit; }
    // Shows a mark for each character.
    void SetHidden(bool hidden);

    // What is being typed in, or null.
    static PhEditBox* Editing();
    void BeginEdit();
    // Puts the old text back unless `keep`.
    void EndEdit(bool keep);
    std::function<void(bool kept)> on_edit_end;
    // One character: 8 deletes, 13 keeps the text and 27 does not.
    void Type(char16_t character);

    bool modal() const override { return Editing() == this; }
    void OnKeycode(const KeyEvent& event, const FrameClock& clock) override;
    void Update(const FrameClock& clock) override;
    void DrawAt(DrawContext& context, const Vec3& at) const override;

private:
    void Show();

    PhText text_;
    std::u16string value_, before_;
    std::size_t limit_ = 0;
    bool hidden_ = false;
    float caret_frames_ = 0.0f;
};

// An image for controls, from system_plugin. Empty if there is none, as in the tests.
PAF_API std::optional<View::LoadedTexture> DefaultTexture(std::string_view name);

}  // namespace paf
