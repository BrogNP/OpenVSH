#include "paf/text.h"

#include "paf/log.h"

#include <bit>
#include <utility>

namespace paf {
namespace {

// The rectangles of the blurred images: 0x3953D4, 0x39556C and 0x394ECC.
constexpr float kGlowMargin = 47.0f, kShadowMargin = 17.0f;
constexpr float kInset = 1.5f;

Vec3 BlurredSize(const TextSprite& sprite, float margin, float scale) {
    return {(sprite.size.x + margin) * scale, (sprite.size.y + margin) * scale, 0.0f};
}
std::array<float, 4> BlurredRegion(const TextSprite& sprite, float margin) {
    const float inset = kInset / (sprite.size.x + margin);
    return {inset, 0.0f, 1.0f - 2.0f * inset, 1.0f};
}

// Where a text node keeps the shade of its shadow and the layout id of its size.
constexpr std::size_t kShadowColour = 0xAC, kSizeId = 0xDC;

}  // namespace

std::optional<TextSprite> MakeTextSprite(const TextImage& line, bool with_glow) {
    const auto text = CreateTexture(line.image);
    if (!text) return {};
    TextSprite sprite{*text, {}, CreateTexture(MakeTextShadow(line.image)), line.centre,
                      {static_cast<float>(line.image.width),
                       static_cast<float>(line.image.height), 0.0f}};
    if (with_glow) sprite.glow = CreateTexture(MakeTextGlow(line.image));
    return sprite;
}

void ReleaseTextSprite(const TextSprite& sprite) {
    ReleaseTexture(sprite.text);
    if (sprite.glow) ReleaseTexture(*sprite.glow);
    if (sprite.shadow) ReleaseTexture(*sprite.shadow);
}

void DrawTextShadow(DrawContext& context, const TextSprite& sprite, const Vec3& centre,
                    float scale, float grey) {
    if (!sprite.shadow) return;
    DrawSubtracted(context, *sprite.shadow, centre, BlurredSize(sprite, kShadowMargin, scale), grey,
                   BlurredRegion(sprite, kShadowMargin));
}

void DrawTextGlow(DrawContext& context, const TextSprite& sprite, const Vec3& centre, float scale,
                  float alpha) {
    if (!sprite.glow) return;
    DrawSprite(context, *sprite.glow, centre, BlurredSize(sprite, kGlowMargin, scale),
               {1.0f, 1.0f, 1.0f, alpha}, BlurredRegion(sprite, kGlowMargin));
}

// The authored size does not count, only the layout table's. 0x38E750.
PhText::PhText(const Rco::Node& node, const LayoutTable& table)
    : PhWidget(node, table),
      size_(table.Grid(node.U32(kSizeId))),
      shadow_grey_(std::bit_cast<float>(node.U32(kShadowColour))) {
    const auto attributes = WidgetAttributes::Read(node);
    anchor_ = attributes.anchor;
    colour_ = attributes.colour;
}

PhText::~PhText() { Release(); }

void PhText::Release() {
    for (const TextSprite& line : lines_) ReleaseTextSprite(line);
    lines_.clear();
}

void PhText::SetText(std::u16string text) {
    if (text == text_) return;
    text_ = std::move(text);
    Release();
    PhFont* const font = PhFont::Current();
    if (!font || text_.empty()) return;
    const auto lines = font->DrawLines(text_, {.size = size_, .anchor = anchor_});
    if (!lines) {
        Log("text {}: {}", name(), lines.error());
        return;
    }
    for (const TextImage& line : *lines) {
        if (const auto sprite = MakeTextSprite(line, false)) lines_.push_back(*sprite);
    }
}

void PhText::Update(const FrameClock& clock) {
    alpha.Update(clock);
    UpdateChildren(clock);
}

void PhText::DrawAt(DrawContext& context, const Vec3& at) const {
    const float opacity = colour_[3] * alpha.value();
    if (opacity * context.alpha < kMinAlpha) return;
    const Vec3 from{at.x + position().x, at.y + position().y, at.z + position().z};
    for (const TextSprite& line : lines_) {
        const Vec3 centre{from.x + line.centre.x, from.y + line.centre.y, from.z};
        if (shadow_) {
            DrawTextShadow(context, line,
                           {centre.x + shadow_->x, centre.y + shadow_->y, centre.z}, 1.0f,
                           shadow_grey_ * opacity);
        }
        DrawSprite(context, line.text, centre, line.size,
                   {colour_[0], colour_[1], colour_[2], opacity});
    }
}

}  // namespace paf
