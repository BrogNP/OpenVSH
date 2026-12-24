#pragma once

#include "paf/custom_render.h"
#include "paf/export.h"
#include "paf/key_repeat.h"
#include "paf/layout_table.h"
#include "paf/rco.h"
#include "paf/timer.h"

#include <array>
#include <optional>
#include <string>

namespace paf {

// Layout space has its origin at the centre of the screen, with y pointing up.
struct Vec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    bool operator==(const Vec3&) const = default;
};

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
    void MoveTo(const Vec3& target, float duration_ms, const FrameClock& clock);
    void Update(const FrameClock& clock);

private:
    Vec3 value_;
    Vec3 from_;
    Vec3 target_;
    std::optional<PhTimer> timer_;
};

class PAF_API PhWidget {
public:
    PhWidget(const Rco::Node& node, const LayoutTable& table);
    virtual ~PhWidget();
    PhWidget(const PhWidget&) = delete;
    PhWidget& operator=(const PhWidget&) = delete;

    const std::string& name() const { return name_; }
    const Vec3& position() const { return position_; }

    virtual void OnKeycode(const KeyEvent&, const FrameClock&) {}
    virtual void Update(const FrameClock&) {}
    virtual void Draw(DrawContext&) const {}

    // The one widget that receives keys, or null.
    static PhWidget* Focused();
    void SetFocus();

private:
    std::string name_;
    Vec3 position_;
};

}  // namespace paf
