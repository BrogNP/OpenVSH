#pragma once

#include "paf/font.h"
#include "paf/widget.h"

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace paf {

// One row of a list: an icon with a title and a description to its right.
// Focusing a row enlarges its icon. vsh.elf: init 0x3FD29C, layout 0x3F85BC,
// targets 0x400DA8.
class PAF_API PhXmItem {
public:
    // The firmware numbers the first three 4, 5 and 6. The last is a widget of its
    // own there, which sysconf_plugin adds to the focused row.
    enum class Text { Title, Description, Value, Explanation };
    static constexpr std::size_t kTexts = 4;

    // `type` is that of the list. 2, for rows with a value, is laid out by 0x3FADEC.
    explicit PhXmItem(const LayoutTable& table, int type = 0);
    PhXmItem(const PhXmItem&) = delete;
    PhXmItem& operator=(const PhXmItem&) = delete;

    // Row contents.
    void SetIcon(gfx::TextureId texture) { texture_ = texture; }
    void SetIcon(std::unique_ptr<CustomDraw> icon) { custom_ = std::move(icon); }
    void SetIconSize(const Vec3& size) { icon_size_ = size; }  // style 0x64, when focused
    // An image to subtract behind the icon, as large as it. Slot 0xE of the row.
    void SetShadow(gfx::TextureId texture) { shadow_ = texture; }
    // One over the icon with a size of its own, when focused. Slot 3.
    void SetBadge(gfx::TextureId texture, const Vec3& size) { badge_ = {texture, size}; }
    void SetTextX(float x) { text_x_[0] = text_x_[1] = x; }    // style 0x69
    // Style 0x6C.
    void SetValuePosition(float x, float y) { text_x_[2] = x, text_y_[2] = y; }
    // Logs and shows nothing if the text cannot be drawn.
    void SetText(Text which, std::u16string_view text);
    void SetTitleWidth(float width) { text_width_[1] = width; }
    // How far a text reaches to the right of where it starts.
    float TextWidth(Text which) const;
    // Opacity while unfocused, on top of the list's own: styles 0x54 and 0x58.
    void SetUnfocusedAlpha(Text which, float alpha);
    // The same while focused, applied at once: style 0x55 for the title.
    void SetFocusedAlpha(Text which, float alpha);
    // Fades the icon in. Style 0x1000021.
    void FadeInIcon(float duration_ms, const FrameClock& clock);

    // Pictures and short texts that follow a part of the row. paf_0xD8E06B04.
    struct Extra {
        enum class To {
            Row,          // a child of the row, which stays where it is
            Icon,         // 0x71: moves, grows and fades with the icon
            Description,  // 0x380: starts where the description does, and fades with it
        };
        To to = To::Row;
        Vec3 offset;                          // of its centre
        Vec3 size;                            // of the picture
        std::optional<gfx::TextureId> texture;
        std::optional<Vec3> parts;            // the picture's own size, if cut in three along x
        std::array<float, 4> colour{1.0f, 1.0f, 1.0f, 1.0f};
        std::u16string text;                  // instead of the picture
        float text_size = 0.0f, wrap_width = 0.0f;
        std::uint16_t anchor = anchor::Centre | anchor::Middle;
    };
    // Adds one, or replaces the one with this name and keeps its opacity. New ones appear
    // over `fade_ms`, after a wait.
    void SetExtra(const std::string& name, const Extra& extra, float fade_ms, float delay_ms,
                  const FrameClock& clock);
    void FadeExtra(const std::string& name, float alpha, float ms, const FrameClock& clock);
    void RemoveExtra(const std::string& name) { extras_.erase(name); }
    bool HasExtra(const std::string& name) const { return extras_.contains(name); }

    // 0x3B8800 and 0x3B877C. A duration of 0 applies at once.
    void SetFocused(bool focused, float duration_ms, const FrameClock& clock);
    // The pulsing glow behind the title. Starting again restarts the pulse;
    // ending removes it at once. 0x3BAA64 and 0x3BA9D4.
    void BlinkStart(const FrameClock& clock);
    void BlinkEnd();
    void Update(const FrameClock& clock);
    // The list's opacity for each text.
    using TextAlphas = std::array<float, kTexts>;
    void Draw(DrawContext& context, const Vec3& at, float alpha, const TextAlphas& texts) const;

    // The opacity of this row's texts, on top of the list's. 0x23A4B8 in explore_plugin.
    void SetLabelAlpha(float alpha, float duration_ms, const FrameClock& clock) {
        label_alpha_.MoveTo(alpha, duration_ms, clock);
    }
    // Moves the icon, and what lies on it, away from its place. IconMove, 0x3B8520.
    void MoveIcon(const Vec3& offset, float duration_ms, const FrameClock& clock) {
        icon_offset_.MoveTo(offset, duration_ms, clock);
    }
    float LabelAlpha() const { return label_alpha_.value(); }
    const Vec3& IconOffset() const { return icon_offset_.value(); }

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
        std::array<float, kTexts> text;  // opacity
    };
    State Target() const;

    std::optional<gfx::TextureId> texture_;
    std::unique_ptr<CustomDraw> custom_;
    std::optional<gfx::TextureId> shadow_;
    std::optional<std::pair<gfx::TextureId, Vec3>> badge_;
    Vec3 icon_size_;
    std::array<float, kTexts> text_x_{};
    std::array<float, kTexts> text_y_;
    std::array<float, kTexts> text_size_;
    std::array<float, kTexts> text_width_{};  // to wrap at, or 0
    std::array<float, kTexts> unfocused_alpha_{1.0f, 1.0f, 1.0f, 1.0f};
    std::array<float, kTexts> focused_alpha_{1.0f, 1.0f, 1.0f, 1.0f};
    std::array<std::vector<Line>, kTexts> lines_;
    struct ExtraState {
        Extra extra;
        std::vector<Line> lines;
        AnimatedValue alpha{0.0f};
        float wait_ms = 0.0f, fade_ms = 0.0f;  // until it appears
    };
    std::map<std::string, ExtraState> extras_;
    void DrawExtra(DrawContext& context, const ExtraState& state, const Vec3& at, float alpha,
                   float description) const;

    bool focused_ = false;
    State now_{};
    State from_{};
    std::optional<PhTimer> timer_;
    float icon_alpha_ = 1.0f;
    std::optional<PhTimer> icon_timer_;
    AnimatedValue label_alpha_{1.0f};
    AnimatedPosition icon_offset_;
    float glow_ = 0.0f;
    std::optional<PhTimer> glow_timer_;  // 0x100000E
};

// The rows of one category, or of a submenu. Only rows near the focused one have a widget, so
// the owner fills each row in when asked. vsh.elf: constructor 0x3B6B64,
// OnKeycode 0x3B6E7C.
class PAF_API PhXmList : public PhWidget {
public:
    explicit PhXmList(const LayoutTable& table) : PhXmList(std::string(), table) {}
    PhXmList(std::string name, const LayoutTable& table)
        : PhWidget(std::move(name)), table_(&table) {
        SetItemType(0);
    }
    PhXmList(const PhXmList&) = delete;
    PhXmList& operator=(const PhXmList&) = delete;

    // Chooses the layout: 1 for the rows of a category, 2 for those of a submenu.
    // 0x3B2E04.
    void SetItemType(int type);

    // onCreateItem (0x80004): fill in the row with this index.
    std::function<void(PhXmItem&, int)> on_create_item;
    // Up or Down is about to move the focus (0x80008); it has moved (0x80003).
    std::function<void()> on_scroll;
    std::function<void(int now, int before)> on_focus_change;
    // The focused row was chosen, or its button is still held.
    std::function<void(bool repeat)> on_push;
    // The triangle button, and circle, which only submenus listen to.
    std::function<void()> on_menu, on_cancel;
    std::function<void()> on_push_sound;  // before it, once: 0x80007

    // Replaces every row at once. 0x3B0FE4 followed by 0x3B0EEC.
    void SetItemNum(int count, int current, const FrameClock& clock);
    // Adds one row and moves the others aside. 0x3B7644.
    void InsertItem(int index, float duration_ms, const FrameClock& clock);

    // False at the ends of the list. 0x3B2094 and 0x3B1E08.
    bool ScrollPrevious(float duration_ms, const FrameClock& clock);
    bool ScrollNext(float duration_ms, const FrameClock& clock);

    void OnKeycode(const KeyEvent& event, const FrameClock& clock) override;

    // The title of the focused row only glows while the list has the focus.
    // 0x3B0D90 and 0x3B4484.
    void FocusIn(const FrameClock& clock);
    void FocusOut();

    // 0x3AF218. A duration of 0 applies at once.
    void SetShown(bool shown, float duration_ms, const FrameClock& clock,
                  Curve curve = Curve::Damp);

    // The opacity of the focused row, and of the others: 0x51 and 0x52, 0x3B069C.
    void SetFocusItemAlpha(float alpha, float duration_ms, const FrameClock& clock);
    void SetOtherItemAlpha(float alpha, float duration_ms, const FrameClock& clock);
    // The opacity of the rows' texts. 0x3B07A8.
    void SetLabelAlpha(float alpha, float duration_ms, const FrameClock& clock);
    // Only the titles of the rows without the focus, and only the values. 0x3B4EA4
    // and 0x3B4F5C.
    void SetOtherLabelAlpha(float alpha, float duration_ms, const FrameClock& clock);
    void SetValueLabelAlpha(float alpha, float duration_ms, const FrameClock& clock);
    // Takes the texts away at once, or brings them back. 0x3BA550 and 0x3BA51C.
    void ShowLabels(bool shown) { labels_shown_ = shown; }
    // Moves every row but the focused one from its resting place, and back.
    void MoveOtherItems(float x, float z, float duration_ms, const FrameClock& clock);
    void UpdateForm(float duration_ms, const FrameClock& clock) { Place(duration_ms, clock); }

    void Update(const FrameClock& clock) override;
    void DrawAt(DrawContext& context, const Vec3& at) const override;

    int count() const { return count_; }
    int current() const { return current_; }  // 0 when empty
    float alpha() const { return alpha_.value(); }
    float ItemAlpha(int index) const {
        return index == current_ ? focus_item_alpha_.value() : other_item_alpha_.value();
    }
    float LabelAlpha() const { return labels_shown_ ? label_alpha_.value() : 0.0f; }
    // The list's opacity for the texts of a row. The explanation keeps its own.
    PhXmItem::TextAlphas TextAlphas(int index) const;
    const PhXmItem* item(int index) const;  // null if the row has no widget
    PhXmItem* item(int index);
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
    int type_ = 0;

    bool has_focus_ = false;  // 0x3A1
    int count_ = 0;
    int current_ = 0;
    std::map<int, PhXmItem> items_;
    AnimatedPosition origin_;  // "xlist_orig", which slides under a fixed focus point
    int repeats_ = 0;          // 0x2C4

    AnimatedValue alpha_{1.0f};
    AnimatedValue focus_item_alpha_{1.0f};
    AnimatedValue other_item_alpha_{1.0f};
    AnimatedValue label_alpha_{1.0f};
    AnimatedValue other_label_alpha_{1.0f};
    AnimatedValue value_label_alpha_{1.0f};
    bool labels_shown_ = true;
};

}  // namespace paf
