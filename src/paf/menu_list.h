#pragma once

#include "paf/text.h"
#include "paf/widget.h"

#include <array>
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

    // What a row can have of its own: styles 0x32 and 0x33 for the colour, whether it
    // is selected or not, and 0x14 for the size of the text.
    struct Look {
        std::optional<std::array<float, 3>> colour;
        std::optional<float> text_size;
    };
    void AddItem(std::u16string text) { AddItem(std::move(text), {}); }
    void AddItem(std::u16string text, const Look& look) {
        items_.push_back({.text = std::move(text), .look = look});
    }
    // Between rows (style 3), and of the text (style 0x14). Set before drawing.
    void SetPitch(float pitch) { pitch_ = pitch; }
    void SetTextSize(float size) { text_size_ = size; }
    // Style 0x53 of a row: it can be selected but not chosen.
    void SetEnabled(int index, bool enabled) { items_[index].enabled = enabled; }
    bool enabled(int index) const { return items_[index].enabled; }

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
        Look look;
        AnimatedValue scale{1.0f};
        bool enabled = true;
        bool was_selected = false;  // moves its shadow: see DrawAt
    };
protected:
    static const TextSprite* Draw(const std::u16string& text, float size);

    void SetVisibleRows(int rows) { visible_ = rows; }
    float text_size() const { return text_size_; }
    const std::u16string& text(int index) const { return items_[index].text; }
    bool has_focus() const { return has_focus_; }

private:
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

// Such a list with a box in front of each row that can be ticked. vsh.elf:
// paf::PhCheckBoxList (0x81C), 0x3DBBEC to 0x3DE1C8.
class PAF_API PhCheckBoxList : public PhMenuList {
public:
    PhCheckBoxList(const Rco::Node& node, const LayoutTable& table);

    void AddCheckBox(std::u16string text);
    void SetCheck(int index, bool checked, bool animate);  // 0x3DCF0C
    bool GetCheck(int index) const { return checks_[index].checked; }
    // Which of the image's frames a row shows.
    int Frame(int index) const;
    // From the left edge of the boxes to the end of the longest row, and the part of it
    // that is the box.
    float RowWidth() const;
    static float BoxWidth();

    // The box is ticked, or not, by the time this is called.
    std::function<void(int index)> on_check;
    // Up on the first row and down on the last one.
    std::function<void()> on_leave_up, on_leave_down;

    void OnKeycode(const KeyEvent& event, const FrameClock& clock) override;
    void Update(const FrameClock& clock) override;
    void DrawAt(DrawContext& context, const Vec3& at) const override;

    static constexpr int kFrames = 7;

private:
    struct Check {
        bool checked = false;
        float ms = 0.0f;  // since it was ticked
    };
    std::vector<Check> checks_;
};

}  // namespace paf
