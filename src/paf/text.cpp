#include "paf/text.h"

#include "paf/log.h"

#include <algorithm>
#include <bit>
#include <cmath>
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

// Where a text node keeps the alignment of its lines, whether they wrap, its shadow
// and the layout ids of its size and of the room between lines. 0x35F82C, case 0xD.
constexpr std::size_t kAlignment = 0x68, kWrap = 0x69, kHasShadow = 0x6C;
constexpr std::size_t kShadowX = 0xA0, kShadowY = 0xA4, kShadowColour = 0xAC;
constexpr std::size_t kSizeId = 0xDC, kSpacingId = 0xE0;

}  // namespace

std::optional<TextSprite> MakeTextSprite(const TextImage& line, bool with_glow) {
    const auto text = CreateTexture(line.image);
    if (!text) return {};
    TextSprite sprite{*text, {}, CreateTexture(MakeTextShadow(line.image)), line.centre,
                      {static_cast<float>(line.image.width),
                       static_cast<float>(line.image.height), 0.0f}};
    for (const TextPicture& picture : line.pictures) {
        if (const auto texture = CreateTexture(*picture.image)) {
            sprite.pictures.push_back({*texture, picture.centre, picture.size});
        }
    }
    if (with_glow) sprite.glow = CreateTexture(MakeTextGlow(line.image));
    return sprite;
}

void ReleaseTextSprite(const TextSprite& sprite) {
    ReleaseTexture(sprite.text);
    if (sprite.glow) ReleaseTexture(*sprite.glow);
    if (sprite.shadow) ReleaseTexture(*sprite.shadow);
    for (const auto& picture : sprite.pictures) ReleaseTexture(picture.texture);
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
      size_(table.Grid(node.U32(kSizeId) & 0xFFFF)),
      shadow_grey_(std::bit_cast<float>(node.U32(kShadowColour))) {
    const auto attributes = WidgetAttributes::Read(node);
    anchor_ = attributes.anchor;
    colour_ = attributes.colour;
    alignment_ = node.data.at(kAlignment);
    const Vec3 box = attributes.size.Resolve(table);
    SetBox(box.x, box.y);
    SetWrap(node.data.at(kWrap) != 0, table.Grid(node.U32(kSpacingId) & 0xFFFF));
    if (node.data.at(kHasShadow) != 0) {
        shadow_ = Vec3{std::bit_cast<float>(node.U32(kShadowX)),
                       std::bit_cast<float>(node.U32(kShadowY)), 0.0f};
    }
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
    extent_ = {};
    PhFont* const font = PhFont::Current();
    if (!font || text_.empty()) return;
    const int side = anchor_ & 0x0F, end = anchor_ & 0xF0;
    const std::uint16_t alignment =
        alignment_.value_or(static_cast<std::uint16_t>(side <= anchor::Right ? side : 0));
    // A box has its lines at its upper edge; otherwise they are placed as a whole.
    const bool in_box = box_.y > 0.0f && end != anchor::Baseline;
    auto lines = font->DrawLines(
        text_, {.size = size_,
                .anchor = static_cast<std::uint16_t>(alignment | (in_box ? anchor::Top : end)),
                .wrap_width = wrap_ ? box_.x : 0.0f,
                .line_spacing = spacing_});
    if (!lines) {
        Log("text {}: {}", name(), lines.error());
        return;
    }
    // Every image has a border of one pixel at each side.
    for (const TextImage& line : *lines) {
        extent_.x = std::max(extent_.x, static_cast<float>(line.image.width) - 2.0f);
    }
    const auto count = static_cast<float>(lines->size());
    extent_.y = count * size_ + (count - 1.0f) * spacing_;

    // From the edge of the box that the lines keep to, to the widget's position.
    const float width = box_.x > 0.0f && side != anchor::Block ? box_.x : extent_.x;
    const auto from_left = [&](int which) {
        return which == anchor::Left ? 0.0f : which == anchor::Right ? width : width * 0.5f;
    };
    const float right = from_left(alignment) - from_left(side);
    const float up = !in_box                 ? 0.0f
                     : end == anchor::Top    ? 0.0f
                     : end == anchor::Bottom ? box_.y
                                             : box_.y * 0.5f;
    for (TextImage& line : *lines) {
        line.centre.x += std::round(right);
        line.centre.y += std::round(up);
        for (TextPicture& picture : line.pictures) {
            picture.centre.x += std::round(right);
            picture.centre.y += std::round(up);
        }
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
        for (const TextSprite::Picture& picture : line.pictures) {
            DrawSprite(context, picture.texture,
                       {from.x + picture.centre.x, from.y + picture.centre.y, from.z}, picture.size,
                       {1.0f, 1.0f, 1.0f, opacity});
        }
    }
}

}  // namespace paf
