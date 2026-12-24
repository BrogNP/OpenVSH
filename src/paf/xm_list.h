#pragma once

#include "paf/font.h"
#include "paf/widget.h"

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace paf {

// One row of a list: an icon with a title and a description to its right.
// Focusing a row enlarges its icon. vsh.elf: init 0x3FD29C, layout 0x3F85BC,
// targets 0x400DA8.
class PAF_API PhXmItem {
public:
    // The firmware numbers these 4 and 5.
    enum class Text { Title, Description };

    explicit PhXmItem(const LayoutTable& table);
    PhXmItem(const PhXmItem&) = delete;
    PhXmItem& operator=(const PhXmItem&) = delete;

    // Row contents.
    void SetIcon(gfx::TextureId texture) { texture_ = texture; }
    void SetIcon(std::unique_ptr<CustomDraw> icon) { custom_ = std::move(icon); }
    void SetIconSize(const Vec3& size) { icon_size_ = size; }  // style 0x64, when focused
    void SetTextX(float x) { text_x_ = x; }                    // style 0x69
    // Logs and shows nothing if the text cannot be drawn.
    void SetText(Text which, std::u16string_view text);
    void SetTitleWidth(float width) { title_width_ = width; }
    // Opacity while unfocused, on top of the list's own: styles 0x54 and 0x58.
    void SetUnfocusedAlpha(Text which, float alpha);
    // Fades the icon in. Style 0x1000021.
    void FadeInIcon(float duration_ms, const FrameClock& clock);

    // 0x3B8800 and 0x3B877C. A duration of 0 applies at once.
    void SetFocused(bool focused, float duration_ms, const FrameClock& clock);
    // The pulsing glow behind the title. Starting again restarts the pulse;
    // ending removes it at once. 0x3BAA64 and 0x3BA9D4.
    void BlinkStart(const FrameClock& clock);
    void BlinkEnd();
    void Update(const FrameClock& clock);
    void Draw(DrawContext& context, const Vec3& at, float alpha) const;

    AnimatedPosition position;  // relative to the list's rows

    float scale() const { return now_.scale; }
    float IconAlpha() const { return icon_alpha_; }
    float GlowStrength() const { return glow_; }  // style 0x43; 0 while off
    float TextAlpha(Text which) const { return now_.text[static_cast<int>(which)]; }
    std::size_t LineCount(Text which) const {
        return lines_[static_cast<int>(which)].size();
    }
    Vec3 IconSize() const {
        return {icon_size_.x * now_.scale, icon_size_.y * now_.scale, 0.0f};
    }

    struct Line {
        gfx::TextureId texture;
        Vec3 centre, size;
        std::optional<gfx::TextureId> glow;
    };

private:
    struct State {
        float scale;
        std::array<float, 2> text;  // opacity
    };
    State Target() const;

    std::optional<gfx::TextureId> texture_;
    std::unique_ptr<CustomDraw> custom_;
    Vec3 icon_size_;
    float text_x_ = 0.0f;
    float title_width_;
    std::array<float, 2> text_y_;
    std::array<float, 2> text_size_;
    std::array<float, 2> unfocused_alpha_{1.0f, 1.0f};
    std::array<std::vector<Line>, 2> lines_;

    bool focused_ = false;
    State now_{};
    State from_{};
    std::optional<PhTimer> timer_;
    float icon_alpha_ = 1.0f;
    std::optional<PhTimer> icon_timer_;
    float glow_ = 0.0f;
    std::optional<PhTimer> glow_timer_;  // 0x100000E
};

// The rows of one category. Only rows near the focused one have a widget, so
// the owner fills each row in when asked. vsh.elf: constructor 0x3B6B64,
// OnKeycode 0x3B6E7C.
class PAF_API PhXmList {
public:
    explicit PhXmList(const LayoutTable& table) : table_(&table) { SetItemType(0); }
    PhXmList(const PhXmList&) = delete;
    PhXmList& operator=(const PhXmList&) = delete;

    // Chooses the row spacing: 1 for the rows of a category. 0x3B2E04.
    void SetItemType(int type);

    // onCreateItem (0x80004): fill in the row with this index.
    std::function<void(PhXmItem&, int)> on_create_item;
    // Up or Down is about to move the focus (0x80008); it has moved (0x80003).
    std::function<void()> on_scroll;
    std::function<void(int now, int before)> on_focus_change;

    // Replaces every row at once. 0x3B0FE4 followed by 0x3B0EEC.
    void SetItemNum(int count, int current, const FrameClock& clock);
    // Adds one row and moves the others aside. 0x3B7644.
    void InsertItem(int index, float duration_ms, const FrameClock& clock);

    // False at the ends of the list. 0x3B2094 and 0x3B1E08.
    bool ScrollPrevious(float duration_ms, const FrameClock& clock);
    bool ScrollNext(float duration_ms, const FrameClock& clock);

    void OnKeycode(const KeyEvent& event, const FrameClock& clock);

    // The title of the focused row only glows while the list has the focus.
    // 0x3B0D90 and 0x3B4484.
    void FocusIn(const FrameClock& clock);
    void FocusOut();

    // 0x3AF218. A duration of 0 applies at once.
    void SetShown(bool shown, float duration_ms, const FrameClock& clock);

    void Update(const FrameClock& clock);
    void Draw(DrawContext& context, const Vec3& at) const;

    int count() const { return count_; }
    int current() const { return current_; }  // 0 when empty
    float alpha() const { return alpha_; }
    const PhXmItem* item(int index) const;  // null if the row has no widget
    Vec3 ItemPosition(int index) const;     // relative to the list

private:
    float RestingY(int index) const;
    PhXmItem& Create(int index, const FrameClock& clock);
    void Recycle(const FrameClock& clock);                      // 0x3B1744
    void Place(float duration_ms, const FrameClock& clock);     // 0x3B09A4
    void Scroll(int step, float duration_ms, const FrameClock& clock);

    const LayoutTable* table_;
    float pitch_ = 0.0f, gap_above_ = 0.0f, gap_below_ = 0.0f;
    int rows_above_ = 0, rows_below_ = 0;

    bool has_focus_ = false;  // 0x3A1
    int count_ = 0;
    int current_ = 0;
    std::map<int, PhXmItem> items_;
    AnimatedPosition origin_;  // "xlist_orig", which slides under a fixed focus point
    int repeats_ = 0;          // 0x2C4

    float alpha_ = 1.0f;
    float alpha_from_ = 1.0f;
    float alpha_target_ = 1.0f;
    std::optional<PhTimer> alpha_timer_;
};

}  // namespace paf
