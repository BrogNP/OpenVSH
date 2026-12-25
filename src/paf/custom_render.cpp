#include "paf/custom_render.h"

#include "paf/widget.h"

#include <algorithm>
#include <cmath>

namespace paf {
namespace {
CustomRender g_render = nullptr;
TextureFactory g_textures;

void Draw(DrawContext& context, gfx::PipelineId pipeline, gfx::TextureId texture,
          const Vec3& centre, const Vec3& size, const std::array<float, 4>& colour,
          const std::array<float, 4>& region, float angle = 0.0f) {
    const float depth = DepthScale(centre.z);
    struct Constants {
        std::array<float, 4> centre, axes, colour, region;
    };
    // To the output's coordinates, which run from -1 to 1.
    const float to_x = depth / 960.0f, to_y = depth / 540.0f;
    const float cosine = std::cos(angle), sine = std::sin(angle);
    gfx::Draw& draw = context.list.emplace_back();
    draw.pipeline = pipeline;
    draw.textures.fill(texture);
    draw.SetConstants(Constants{
        {centre.x * to_x, centre.y * to_y, 0.0f, 0.0f},
        {size.x * cosine * to_x, size.x * sine * to_y, -size.y * sine * to_x,
         size.y * cosine * to_y},
        colour, region});
}

}  // namespace

void DrawSprite(DrawContext& context, gfx::TextureId texture, const Vec3& centre, const Vec3& size,
                const std::array<float, 4>& colour, const std::array<float, 4>& region,
                float angle) {
    Draw(context, context.sprite, texture, centre, size,
         {colour[0], colour[1], colour[2], colour[3] * context.alpha}, region, angle);
}

void DrawParts(DrawContext& context, gfx::TextureId texture, const Vec3& texture_size,
               const Parts& parts, const Vec3& centre, const Vec3& size,
               const std::array<float, 4>& colour) {
    // Start and length of each part along one axis, in the image (0 to 1) and in the
    // rectangle (from its start).
    struct Part {
        float from, length, at, extent;
    };
    const auto cut = [&](bool divided, float image, float whole) {
        std::array<Part, 3> result{{{0.0f, 1.0f, 0.0f, whole}, {}, {}}};
        if (!divided) return result;
        constexpr float kThird = 1.0f / 3.0f;
        const float edge = std::min(image * kThird * parts.scale, whole * 0.5f);
        result = {{{0.0f, kThird, 0.0f, edge},
                   {kThird, kThird, edge, whole - 2.0f * edge},
                   {2.0f * kThird, kThird, whole - edge, edge}}};
        return result;
    };
    for (const Part& y : cut(parts.y, texture_size.y, size.y)) {
        for (const Part& x : cut(parts.x, texture_size.x, size.x)) {
            if (x.extent <= 0.0f || y.extent <= 0.0f) continue;
            DrawSprite(context, texture,
                       {centre.x - size.x * 0.5f + x.at + x.extent * 0.5f,
                        centre.y + size.y * 0.5f - y.at - y.extent * 0.5f, centre.z},
                       {x.extent, y.extent, 0.0f}, colour, {x.from, y.from, x.length, y.length});
        }
    }
}

void DrawSubtracted(DrawContext& context, gfx::TextureId texture, const Vec3& centre,
                    const Vec3& size, float grey, const std::array<float, 4>& region) {
    const float amount = grey * context.alpha;
    Draw(context, context.subtract, texture, centre, size, {amount, amount, amount, 0.0f}, region);
}

void DrawSoftened(DrawContext& context, gfx::TextureId texture, const Vec3& centre,
                  const Vec3& size, const std::array<float, 4>& colour) {
    const float amount = colour[3] * context.alpha;
    Draw(context, context.soften, texture, centre, size,
         {colour[0] * amount, colour[1] * amount, colour[2] * amount, 0.0f},
         {0.0f, 0.0f, 1.0f, 1.0f});
}

void SetTextureFactory(const TextureFactory& factory) { g_textures = factory; }

std::optional<gfx::TextureId> CreateTexture(const gfx::Image& image) {
    if (!g_textures.create) return {};
    return g_textures.create(image);
}

void ReleaseTexture(gfx::TextureId texture) {
    if (g_textures.release) g_textures.release(texture);
}

void SetCustomRender(CustomRender render) { g_render = render; }
CustomRender GetCustomRender() { return g_render; }

}  // namespace paf
