#pragma once

#include "gfx/draw_list.h"
#include "paf/export.h"

#include <cstdint>

namespace paf {

struct Vec3;

struct DrawContext {
    gfx::DrawList& list;
    std::uint32_t width, height;  // of the output, in pixels
};

// Content a plugin draws in place of a widget's own image. The firmware keeps
// it at widget +0x3C. The widget owns it, so the plugin that made it must
// outlive the widget; views stop in reverse load order, which ensures that.
class CustomDraw {
public:
    virtual ~CustomDraw() = default;
    virtual void Draw(DrawContext& context, const Vec3& centre, const Vec3& size, float alpha) = 0;
};

// Runs once a frame, before any widget draws. Null removes it.
// vsh.elf: paf::PhApplication::SetCustomRender.
using CustomRender = void (*)(DrawContext&);
PAF_API void SetCustomRender(CustomRender render);
PAF_API CustomRender GetCustomRender();

}  // namespace paf
