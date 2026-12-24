#pragma once

#include "paf/widget.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace paf {

// A plain list of texts, one of which is selected, as in the option menu. Rows sit
// at a fixed distance and only move once the selection leaves the visible ones.
// vsh.elf: paf::PhMenuList, constructor 0x3D9B78, OnKeycode 0x3DB534.
class PAF_API PhMenuList : public PhWidget {
public:
    // Reads the number of visible rows and where the selected one goes.
    PhMenuList(const Rco::Node& node, const LayoutTable& table);

    void AddItem(std::u16string text) { items_.push_back({.text = std::move(text)}); }
    // Between rows (style 3), and of the text (style 0x14). Set before drawing.
    void SetPitch(float pitch) { pitch_ = pitch; }
    void SetTextSize(float size) { text_size_ = size; }

    // Selects a row and moves the list so that it is in its usual place. 0x3D8DF8.
    void SetSelected(int index);

    std::function<void(int index)> on_push;         // 0x80004
    std::function<void(int index)> on_cursor_move;  // 0x80006
    // Before those, for the sounds: 0x80007 and 0x80008.
    std::function<void()> on_push_sound, on_scroll_sound;

    void OnKeycode(const KeyEvent& event, const FrameClock& clock) override;
    void OnFocusIn() override;
    void OnFocusOut() override;
    void Update(const FrameClock& clock) override;
    void DrawAt(DrawContext& context, const Vec3& at) const override;

    int count() const { return static_cast<int>(items_.size()); }
    int selected() const { return selected_; }
    float top() const { return top_.value(); }  // the first visible row
    float scale(int index) const { return items_[index].scale.value(); }
    float glow() const { return glow_; }
    // The baseline of a row, relative to the list.
    float RowY(int index) const;

private:
    struct Item {
        std::u16string text;
        AnimatedValue scale{1.0f};
        bool was_selected = false;  // moves its shadow: see DrawAt
    };
    struct Image {
        gfx::TextureId text;
        std::optional<gfx::TextureId> glow, shadow;
        Vec3 centre, size;
    };
    static const Image* Draw(const std::u16string& text, float size);

    void ChangeSelected(int index, const FrameClock& clock);  // 0x3D89EC
    void Highlight(bool on, const FrameClock& clock);         // 0x3D87C8

    std::vector<Item> items_;
    int visible_ = 0;
    int selected_pos_ = 0;
    int selected_ = 0;
    float pitch_ = 0.0f;
    float text_size_ = 0.0f;
    bool has_focus_ = false;
    AnimatedValue top_{0.0f};  // timer 0x1000011
    float glow_ = 0.0f;
    std::optional<PhTimer> glow_timer_;  // 0x100000E
};

}  // namespace paf
