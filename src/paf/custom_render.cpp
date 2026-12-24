#include "paf/custom_render.h"

#include "paf/widget.h"

namespace paf {
namespace {
CustomRender g_render = nullptr;
}

void DrawSprite(DrawContext& context, gfx::TextureId texture, const Vec3& centre, const Vec3& size,
                const std::array<float, 4>& colour) {
    // The camera shows the 1920x1080 layout space at exactly its own scale
    // (0x3A2270).
    struct Constants {
        std::array<float, 4> rect, colour;
    };
    gfx::Draw& draw = context.list.emplace_back();
    draw.pipeline = context.sprite;
    draw.textures.fill(texture);
    draw.SetConstants(Constants{
        {centre.x / 960.0f, centre.y / 540.0f, size.x / 960.0f, size.y / 540.0f}, colour});
}

void SetCustomRender(CustomRender render) { g_render = render; }
CustomRender GetCustomRender() { return g_render; }

}  // namespace paf
