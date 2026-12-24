#include "paf/custom_render.h"

#include "paf/widget.h"

namespace paf {
namespace {
CustomRender g_render = nullptr;
TextureFactory g_textures = nullptr;
}

void DrawSprite(DrawContext& context, gfx::TextureId texture, const Vec3& centre, const Vec3& size,
                const std::array<float, 4>& colour, const std::array<float, 4>& region) {
    const float depth = DepthScale(centre.z);
    struct Constants {
        std::array<float, 4> rect, colour, region;
    };
    gfx::Draw& draw = context.list.emplace_back();
    draw.pipeline = context.sprite;
    draw.textures.fill(texture);
    draw.SetConstants(Constants{
        {centre.x * depth / 960.0f, centre.y * depth / 540.0f, size.x * depth / 960.0f,
         size.y * depth / 540.0f},
        colour, region});
}

void SetTextureFactory(TextureFactory factory) { g_textures = factory; }

std::optional<gfx::TextureId> CreateTexture(const gfx::Image& image) {
    if (!g_textures) return {};
    return g_textures(image);
}

void SetCustomRender(CustomRender render) { g_render = render; }
CustomRender GetCustomRender() { return g_render; }

}  // namespace paf
