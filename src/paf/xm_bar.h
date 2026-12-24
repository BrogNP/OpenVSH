#pragma once

#include "paf/widget.h"

#include <functional>
#include <memory>
#include <vector>

namespace paf {

// The row of categories, `xmenu` in xmb_plugin_normal.rco. Each category is a
// list; items inside the lists are not implemented yet.
// vsh.elf: constructor 0x3AEE84, OnKeycode 0x3AF01C.
class PAF_API PhXmBar : public PhWidget {
public:
    static constexpr float kScrollMs = 200.0f;

    PhXmBar(const Rco& rco, const Rco::Node& node, const LayoutTable& table);

    void OnKeycode(const KeyEvent& event, const FrameClock& clock) override;
    void Update(const FrameClock& clock) override;
    void Draw(DrawContext& context) const override;

    // False at the ends of the bar. 0x3AD728 and 0x3AD3BC.
    bool ScrollLeft(float duration_ms, const FrameClock& clock);
    bool ScrollRight(float duration_ms, const FrameClock& clock);

    int count() const { return static_cast<int>(lists_.size()); }
    int current() const { return current_; }
    const std::string& list_name(int index) const { return lists_[index].name; }
    Vec3 IconPosition(int index) const;  // centre, in layout space
    Vec3 icon_size() const { return icon_size_; }
    void SetIcon(int index, std::unique_ptr<CustomDraw> icon);

    // onCursorMove (0x80005): the new category, then the old one.
    std::function<void(int, int)> on_cursor_move;

private:
    struct List {
        std::string name;
        AnimatedPosition position;  // relative to origin_
        std::unique_ptr<CustomDraw> icon;
    };

    void Scroll(int step, float duration_ms, const FrameClock& clock);

    std::vector<List> lists_;
    AnimatedPosition origin_;  // "xmbar_orig", which slides under a fixed focus point
    int current_ = 0;
    float spacing_;    // factor 10
    float gap_left_;   // factor 11, extra distance for lists before the current one
    float gap_right_;  // factor 12, the same for lists after it
    Vec3 icon_offset_;
    Vec3 icon_size_;
};

}  // namespace paf
