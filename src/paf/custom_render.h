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
    gfx::PipelineId subtract;     // see gfx::Renderer::SubtractPipeline
    gfx::PipelineId soften;       // see gfx::Renderer::SoftenPipeline
    float alpha = 1.0f;           // of the widgets above the one being drawn
};

// The camera looks at the plane z = 0 from 2.5 screen heights away and shows it at
// its own scale, so content behind it shrinks towards the middle. 0x3A2270.
inline constexpr float kCameraDistance = 1080.0f * 2.5f;
inline float DepthScale(float z) { return kCameraDistance / (kCameraDistance - z); }

// Sprites fainter than this are not drawn. 0x68DF78.
inline constexpr float kMinAlpha = 0.03f;

// A textured rectangle in layout space, tinted by an RGBA colour.
// `region` is the part of the texture to show: offset, then scale.
// `angle` turns it about its centre, counterclockwise and in radians.
// vsh.elf: paf::PhSPrim::Render 0x36F2B8.
PAF_API void DrawSprite(DrawContext& context, gfx::TextureId texture, const Vec3& centre,
                        const Vec3& size, const std::array<float, 4>& colour,
                        const std::array<float, 4>& region = {0.0f, 0.0f, 1.0f, 1.0f},
                        float angle = 0.0f);

// The same with the image cut in three along x, y or both. The outer parts keep
// their size times `scale`, or half the rectangle if that is less, and the middle
// stretches. vsh.elf: PhSPrimDiv 0x36FF38 and 0x36DAD4.
struct Parts {
    bool x = false, y = false;
    float scale = 1.0f;
};
PAF_API void DrawParts(DrawContext& context, gfx::TextureId texture, const Vec3& texture_size,
                       const Parts& parts, const Vec3& centre, const Vec3& size,
                       const std::array<float, 4>& colour);

// Darkens what is there by an image in one shade of grey. This is what the firmware's
// blend 0xB comes to: d - s * (1 - d) - d * s = d - s. 0x36EB30.
PAF_API void DrawSubtracted(DrawContext& context, gfx::TextureId texture, const Vec3& centre,
                            const Vec3& size, float grey, const std::array<float, 4>& region);
// Blend 9 of the firmware, which spares what is bright: d - s * (1 - d).
PAF_API void DrawSoftened(DrawContext& context, gfx::TextureId texture, const Vec3& centre,
                          const Vec3& size, const std::array<float, 4>& colour);

// Hands images to the renderer and gives textures back to it.
struct TextureFactory {
    gfx::TextureId (*create)(const gfx::Image&) = nullptr;
    void (*release)(gfx::TextureId) = nullptr;
};
PAF_API void SetTextureFactory(const TextureFactory& factory);
// Empty if there is no renderer, as in the tests.
PAF_API std::optional<gfx::TextureId> CreateTexture(const gfx::Image& image);
// For a texture that nothing will draw again.
PAF_API void ReleaseTexture(gfx::TextureId texture);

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
