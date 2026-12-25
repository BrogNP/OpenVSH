#pragma once

#include "paf/custom_render.h"
#include "paf/export.h"
#include "paf/key_repeat.h"
#include "paf/layout_table.h"
#include "paf/rco.h"
#include "paf/timer.h"

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace paf {

// Layout space has its origin at the centre of the screen, with y pointing up.
struct Vec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    bool operator==(const Vec3&) const = default;
};

// Where content sits relative to its position (style 0x12): one value from each
// group. vsh.elf: 0x38DAD0.
namespace anchor {
inline constexpr std::uint16_t Centre = 0x00, Left = 0x01, Right = 0x02;
// Of text only: like Centre, for a box that is no wider than the words.
inline constexpr std::uint16_t Block = 3;
inline constexpr std::uint16_t Middle = 0x00, Top = 0x10, Bottom = 0x20, Baseline = 0x30;
}  // namespace anchor

// An authored vector whose components each name a layout table entry.
// vsh.elf: paf::PhApplication::CalcLayoutValue 0x373A50.
struct PAF_API LayoutVec {
    Vec3 authored;
    std::array<std::uint32_t, 3> ids{};

    Vec3 Resolve(const LayoutTable& table) const;
};

// The 0x58 bytes every widget node starts with. vsh.elf: 0x35F280.
struct PAF_API WidgetAttributes {
    LayoutVec position;
    LayoutVec size;
    std::array<float, 4> colour{};
    Vec3 scale;
    std::uint16_t anchor = 0;  // style 0x12

    static constexpr std::size_t kSize = 0x58;
    // Throws std::runtime_error if the node is too short.
    static WidgetAttributes Read(const Rco::Node& node);
};

// A position that can glide to a new value.
class PAF_API AnimatedPosition {
public:
    const Vec3& value() const { return value_; }
    bool moving() const { return timer_.has_value(); }
    void Set(const Vec3& value);
    // Starts from wherever the value is now, so moves can interrupt each other.
    void MoveTo(const Vec3& target, float duration_ms, const FrameClock& clock,
                Curve curve = Curve::Damp, float delay_ms = 0.0f);
    void Update(const FrameClock& clock);

private:
    Vec3 value_;
    Vec3 from_;
    Vec3 target_;
    std::optional<PhTimer> timer_;
};

// The same for a single number, such as an opacity.
class PAF_API AnimatedValue {
public:
    explicit AnimatedValue(float value) : value_(value) {}

    float value() const { return value_; }
    void Set(float value);
    // A duration of 0 applies at once.
    void MoveTo(float target, float duration_ms, const FrameClock& clock,
                Curve curve = Curve::Damp);
    void Update(const FrameClock& clock);

private:
    float value_;
    float from_ = 0.0f;
    float target_ = 0.0f;
    std::optional<PhTimer> timer_;
};

class PAF_API PhWidget {
public:
    PhWidget(const Rco::Node& node, const LayoutTable& table);
    explicit PhWidget(std::string name) : name_(std::move(name)) {}
    virtual ~PhWidget();
    PhWidget(const PhWidget&) = delete;
    PhWidget& operator=(const PhWidget&) = delete;

    const std::string& name() const { return name_; }
    const Vec3& position() const { return position_; }
    void SetPosition(const Vec3& position) { position_ = position; }

    // Children draw after their parent, placed relative to it.
    PhWidget& AddChild(std::unique_ptr<PhWidget> child);
    void UpdateChildren(const FrameClock& clock);
    // Itself or a widget below it, or null.
    PhWidget* Find(std::string_view name);
    bool Contains(const PhWidget* widget) const;
    std::span<const std::unique_ptr<PhWidget>> children() const { return children_; }

    // Calls `expired` once, after this time. Setting a timer again replaces it.
    // vsh.elf: paf_0x12BB8E3F.
    void SetTimer(int id, float ms, std::function<void()> expired);
    void ClearTimer(int id) { timers_.erase(id); }
    // Its own and those of the widgets below it.
    void UpdateTimers(const FrameClock& clock);
    // Takes out what is due after `ms` more, for the caller to call.
    void CollectExpired(float ms, std::vector<std::function<void()>>& due);

    // While it has the focus, its page does not hear of the cancel button.
    virtual bool modal() const { return false; }
    // Its page deletes it after the next update.
    virtual bool finished() const { return false; }

    // Changes its opacity, if it has one.
    virtual void FadeTo(float, float /*duration_ms*/, const FrameClock&, Curve) {}

    virtual void OnKeycode(const KeyEvent&, const FrameClock&) {}
    virtual void OnFocusIn() {}
    virtual void OnFocusOut() {}
    virtual void Update(const FrameClock&) {}
    virtual void Draw(DrawContext& context) const { DrawAt(context, {}); }
    virtual void DrawAt(DrawContext&, const Vec3&) const {}

    // The one widget that receives keys, or null.
    static PhWidget* Focused();
    void SetFocus();
    static void ClearFocus();

private:
    struct Timer {
        float left_ms;
        std::function<void()> expired;
    };

    std::string name_;
    Vec3 position_;
    std::map<int, Timer> timers_;

protected:
    std::vector<std::unique_ptr<PhWidget>> children_;
};

// An image. vsh.elf: paf::PhPlane.
class PAF_API PhPlane : public PhWidget {
public:
    using PhWidget::PhWidget;

    // The image's own size only matters if it is cut into parts.
    void SetTexture(gfx::TextureId texture, const Vec3& texture_size = {}) {
        texture_ = texture;
        texture_size_ = texture_size;
    }
    void SetSize(const Vec3& size) { size_.Set(size); }
    const Vec3& size() const { return size_.value(); }
    void ResizeTo(const Vec3& size, float duration_ms, const FrameClock& clock,
                  Curve curve = Curve::Damp) {
        size_.MoveTo(size, duration_ms, clock, curve);
    }
    // How the image fills the plane: see DrawParts.
    void SetParts(const Parts& parts) { parts_ = parts; }
    // Darkens the picture by the image instead of drawing it (blend 0xB).
    void SetSubtract(bool subtract) { blend_ = subtract ? Blend::Subtract : Blend::Normal; }
    // The same, but less where it is bright (blend 9).
    void SetSoften() { blend_ = Blend::Soften; }
    // Shows frames that are stacked in one image, top first, in a loop.
    // vsh.elf: vsh::TextureAnimation_Start.
    void StartTextureAnimation(int frames, float frame_ms);

    void FadeTo(float target, float duration_ms, const FrameClock& clock, Curve curve) override {
        alpha.MoveTo(target, duration_ms, clock, curve);
    }
    void Update(const FrameClock& clock) override;
    // `at` is where the plane's position is measured from.
    void DrawAt(DrawContext& context, const Vec3& at) const override;

    AnimatedPosition offset;  // from its position
    AnimatedValue alpha{1.0f};
    AnimatedValue angle{0.0f};  // of its own image, counterclockwise in radians

    int frame() const { return static_cast<int>(elapsed_ms_ / frame_ms_) % frames_; }
    // Centre, relative to the parent. The plane's position is one of its edges if the
    // anchor (style 0x12) says so.
    Vec3 Centre() const;
    void SetAnchor(std::uint16_t anchor) { anchor_ = anchor; }
    // Style 0x17. The alpha comes on top of the plane's own.
    void SetColour(const std::array<float, 4>& colour) { colour_ = colour; }

private:
    std::array<float, 4> colour_{1.0f, 1.0f, 1.0f, 1.0f};
    std::optional<gfx::TextureId> texture_;
    Vec3 texture_size_;
    AnimatedPosition size_;
    Parts parts_;
    enum class Blend { Normal, Subtract, Soften } blend_ = Blend::Normal;
    std::uint16_t anchor_ = 0;
    int frames_ = 1;
    float frame_ms_ = 1.0f;
    float elapsed_ms_ = 0.0f;
};

}  // namespace paf
