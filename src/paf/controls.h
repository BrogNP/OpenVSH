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
    // An image behind the words, or instead of them.
    void SetTexture(const View::LoadedTexture& texture) { texture_ = texture; }
    // One below that image, and one over it that pulses with the focus. With the second
    // one the words do not glow. 0xB90FF595 of paf.
    void SetShadowTexture(const View::LoadedTexture& texture) { shadow_ = texture; }
    void SetFocusTexture(const View::LoadedTexture& texture) { focus_ = texture; }
    // Of the images, which are otherwise as large as they are in the file.
    void SetSize(const Vec3& size) { size_ = size; }
    const Vec3& size() const { return size_; }
    // How the image and the focus are cut. Style 0x22.
    void SetParts(const Parts& parts) { parts_ = parts; }
    void SetTextColour(const std::array<float, 4>& colour) { text_.SetColour(colour); }

    void Update(const FrameClock& clock) override;
    void DrawAt(DrawContext& context, const Vec3& at) const override;

private:
    PhText text_;
    std::optional<View::LoadedTexture> texture_, shadow_, focus_;
    Vec3 size_;
    Parts parts_;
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
    // At most this many characters. Style 0x3E.
    void SetLimit(std::size_t limit) { limit_ = limit; }
    // Shows a mark for each character.
    void SetHidden(bool hidden);
    bool hidden() const { return hidden_; }
    // As it is shown: the text, or the marks.
    std::u16string shown() const;
    // With a title, the on-screen keyboard has a window of its own with the title and the
    // text, and the box shows the new text only afterwards. Style 0x34 and method 0x120.
    void SetTitle(std::u16string title) { title_ = std::move(title); }
    const std::u16string& title() const { return title_; }

    // The on-screen keyboard, which gets the buttons and characters first. Each call
    // returns whether it took care of them.
    class Panel {
    public:
        virtual ~Panel() = default;
        virtual void OnButton(const KeyEvent& event) = 0;
        virtual bool OnCharacter(char16_t character) = 0;
    };
    static void SetPanel(Panel* panel);
    // Called when editing begins, to bring the panel up. vsh.elf keeps it at 0x732EA8.
    static void SetPanelLoader(void (*load)());

    // What is being typed in, or null.
    static PhEditBox* Editing();
    void BeginEdit();
    // Puts the old text back unless `keep`.
    void EndEdit(bool keep);
    std::function<void(bool kept)> on_edit_end;
    // From a PC's keyboard: 8 deletes, 13 keeps the text and 27 does not.
    void OnCharacter(char16_t character);
    // Puts a character at the caret. False if there is no room.
    bool Insert(char16_t character);
    // These say whether there was anything to do.
    bool Backspace();
    bool DeleteAll();
    bool MoveCaret(int by);
    std::size_t caret() const { return caret_; }
    // Whether the blinking caret is there at the moment.
    bool caret_shown() const;

    // The top left corner of its text on the screen, from the last time it was drawn.
    const Vec3& corner() const { return corner_; }
    float height() const;

    bool modal() const override { return Editing() == this; }
    void OnKeycode(const KeyEvent& event, const FrameClock& clock) override;
    void Update(const FrameClock& clock) override;
    void DrawAt(DrawContext& context, const Vec3& at) const override;

private:
    void Show();

    PhText text_;
    PhText before_caret_;  // never drawn, only measured
    std::u16string value_, before_, title_;
    std::size_t caret_ = 0;
    mutable Vec3 corner_;
    std::size_t limit_ = 0;
    bool hidden_ = false;
    float caret_frames_ = 0.0f;
};

// An image for controls, from system_plugin. Empty if there is none, as in the tests.
PAF_API std::optional<View::LoadedTexture> DefaultTexture(std::string_view name);

}  // namespace paf
