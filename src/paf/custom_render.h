#pragma once

#include "gfx/draw_list.h"
#include "gfx/image.h"
#include "paf/export.h"

#include <array>
#include <cstdint>
#include <optional>

namespace paf {

struct Vec3;

struct DrawContext {
    gfx::DrawList& list;
    std::uint32_t width, height;  // of the output, in pixels
    gfx::PipelineId sprite;       // see gfx::Renderer::SpritePipeline
};

// A textured rectangle in layout space, tinted by an RGBA colour.
// `region` is the part of the texture to show: offset, then scale.
// vsh.elf: paf::PhSPrim::Render 0x36F2B8.
PAF_API void DrawSprite(DrawContext& context, gfx::TextureId texture, const Vec3& centre,
                        const Vec3& size, const std::array<float, 4>& colour,
                        const std::array<float, 4>& region = {0.0f, 0.0f, 1.0f, 1.0f});

// Hands an image to the renderer. Empty if there is none, as in the tests.
using TextureFactory = gfx::TextureId (*)(const gfx::Image&);
PAF_API void SetTextureFactory(TextureFactory factory);
PAF_API std::optional<gfx::TextureId> CreateTexture(const gfx::Image& image);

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
