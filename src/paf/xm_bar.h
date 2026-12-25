#pragma once

#include "paf/widget.h"
#include "paf/xm_list.h"

#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace paf {

// How a list draws its category icon and name, which depends on whether the list is the
// selected one. vsh.elf: constructor 0x3EDEC4, vtable 0x6C93B0.
class PAF_API XmListAppear {
public:
    struct State {
        Vec3 position;  // centre, relative to the list
        Vec3 size;
        float alpha = 1.0f;
        float label_alpha = 1.0f;
    };

    explicit XmListAppear(const LayoutTable& table);

    // Styles 0x1000011 and 0x1000012. A duration of 0 applies at once.
    void SetFocused(bool focused, float duration_ms, const FrameClock& clock);
    void SetFocused(bool focused);
    void Update(const FrameClock& clock);

    const Vec3& position() const { return now_.position; }
    const Vec3& size() const { return now_.size; }
    float DrawnAlpha() const;
    float DrawnLabelAlpha() const;

private:
    State focused_;
    State unfocused_;
    State now_;
    State from_;
    State target_;
    std::optional<PhTimer> timer_;
};

// The row of categories, `xmenu` in xmb_plugin_normal.rco. Each category is a
// list of rows, and only the selected one shows them.
// vsh.elf: constructor 0x3AEE84, OnKeycode 0x3AF01C.
class PAF_API PhXmBar : public PhWidget {
public:
    static constexpr float kScrollMs = 200.0f;

    PhXmBar(const Rco& rco, const Rco::Node& node, const LayoutTable& table);

    PhXmBar(const PhXmBar&) = delete;  // the lists refer to it
    PhXmBar& operator=(const PhXmBar&) = delete;

    void OnKeycode(const KeyEvent& event, const FrameClock& clock) override;
    void Update(const FrameClock& clock) override;
    void Draw(DrawContext& context) const override;

    // False at the ends of the bar. 0x3AD728 and 0x3AD3BC.
    bool ScrollLeft(float duration_ms, const FrameClock& clock);
    bool ScrollRight(float duration_ms, const FrameClock& clock);
    // Removes a category, unless it is the last one. 0x3AECF0.
    void DeleteList(int index);

    // Fades every category and the current rows. A duration of 0 applies at once.
    // 0x3ACAFC and 0x3ACAE4.
    void ShowFade(float duration_ms, const FrameClock& clock, float delay_ms = 0.0f) {
        SetFade(1.0f, duration_ms, clock, delay_ms);
    }
    void HideFade(float duration_ms, const FrameClock& clock) { SetFade(0.0f, duration_ms, clock); }
    // Moves the bar to this many steps (factor 0x19) in front of its place, which takes
    // it out of the picture. A duration of 0 applies at once.
    void SetNear(float steps, float duration_ms, const FrameClock& clock, float delay_ms = 0.0f);

    // Makes room for submenus: the bar moves left, only the selected category keeps
    // its icon, and its name and row texts fade. 0 goes back. xmb_plugin 0x2838.
    void SetDepth(int depth, float duration_ms, const FrameClock& clock);

    // The opacity of the icon and name of the selected category, and of the others.
    void SetTopAlpha(float selected, float others, float duration_ms, const FrameClock& clock);

    int count() const { return static_cast<int>(lists_.size()); }
    int current() const { return current_; }
    const std::string& list_name(int index) const { return lists_[index].name; }
    // The rows of a category. Valid until the category is deleted.
    PhXmList& items(int index) { return *lists_[index].items; }
    const PhXmList& items(int index) const { return *lists_[index].items; }
    // The category with this name, or -1.
    int FindList(std::string_view name) const;
    Vec3 IconPosition(int index) const;  // centre, in layout space
    Vec3 IconSize(int index) const { return lists_[index].appear.size(); }
    float IconAlpha(int index) const {
        return lists_[index].appear.DrawnAlpha() * lists_[index].top_alpha.value() * fade_;
    }
    void SetIcon(int index, std::unique_ptr<CustomDraw> icon);
    void SetTexture(int index, gfx::TextureId texture);

    // The category's name. Only the selected list shows it.
    struct Label {
        gfx::TextureId texture;
        Vec3 centre;  // relative to the label's position
        Vec3 size;
    };
    void SetLabel(int index, const Label& label) { lists_[index].label = label; }
    float label_size() const { return label_size_; }
    Vec3 LabelPosition(int index) const;  // middle of the baseline, in layout space
    float LabelAlpha(int index) const {
        return lists_[index].appear.DrawnLabelAlpha() * lists_[index].top_alpha.value() *
               top_label_alpha_.value() * fade_;
    }

    // Left or Right is about to change the category (0x80007). A list whose own
    // on_scroll nobody replaces raises this too. 0x3AE550.
    std::function<void()> on_scroll;
    // onCursorMove (0x80005): the new category, then the old one.
    std::function<void(int, int)> on_cursor_move;

private:
    struct List {
        std::string name;
        AnimatedPosition position;  // relative to origin_
        XmListAppear appear;
        std::unique_ptr<PhXmList> items;
        std::unique_ptr<CustomDraw> icon;
        std::optional<gfx::TextureId> texture;
        std::optional<Label> label;
        AnimatedValue top_alpha{1.0f};  // of the icon and the name
    };

    Vec3 ListPosition(int index) const;  // in layout space
    float ListX(int index) const;
    void Jump(int index);  // 0x3ADB30
    void SetFade(float alpha, float duration_ms, const FrameClock& clock,
                 float delay_ms = 0.0f);  // 0x3ACA08
    void Scroll(int step, float duration_ms, const FrameClock& clock);

    std::vector<List> lists_;
    AnimatedPosition origin_;  // "xmbar_orig", which slides under a fixed focus point
    AnimatedPosition shift_;   // for submenus
    AnimatedValue top_label_alpha_{1.0f};
    int current_ = 0;
    float fade_ = 1.0f;
    float fade_from_ = 1.0f;
    float fade_target_ = 1.0f;
    std::optional<PhTimer> fade_timer_;
    float spacing_;    // factor 10
    float gap_left_;   // factor 11, extra distance for lists before the current one
    float gap_right_;  // factor 12, the same for lists after it
    float depth_x_;    // factor 22, how far the bar moves for each submenu
    float depth_y_;    // factor 26, how far the other lists move
    float near_;       // factor 25
    float target_x_ = 0.0f, target_z_ = 0.0f;  // of shift_
    float label_y_;
    float label_size_;
};

}  // namespace paf
