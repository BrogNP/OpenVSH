#pragma once

#include "paf/font.h"
#include "paf/widget.h"

#include <optional>
#include <string>
#include <vector>

namespace paf {

// A line of text with the blurred images that go behind it.
struct TextSprite {
    gfx::TextureId text;
    std::optional<gfx::TextureId> glow, shadow;
    Vec3 centre, size;
    // Only PhText draws these.
    struct Picture {
        gfx::TextureId texture;
        Vec3 centre, size;
    };
    std::vector<Picture> pictures{};
};
// Empty if there is no renderer, as in the tests.
std::optional<TextSprite> MakeTextSprite(const TextImage& line, bool with_glow);
void ReleaseTextSprite(const TextSprite& sprite);

// `centre` is where the text's own image is, or for the shadow where it falls.
void DrawTextShadow(DrawContext& context, const TextSprite& sprite, const Vec3& centre,
                    float scale, float grey);
void DrawTextGlow(DrawContext& context, const TextSprite& sprite, const Vec3& centre, float scale,
                  float alpha);

// The shadow of text that nobody asked for anything else: 0x38BF74.
inline constexpr Vec3 kTextShadow{3.0f, -3.0f, 0.0f};
inline constexpr float kTextShadowGrey = 0.25f;

// A widget that shows text. vsh.elf: paf::PhText.
class PAF_API PhText : public PhWidget {
public:
    PhText(const Rco::Node& node, const LayoutTable& table);
    explicit PhText(std::string name) : PhWidget(std::move(name)) {}
    ~PhText() override;

    const std::u16string& text() const { return text_; }
    void SetText(std::u16string text);
    float size() const { return size_; }
    // This and the setters below count from the next SetText on.
    void SetSize(float size) { size_ = size; }
    // Where the box is; the lines are aligned to it unless SetAlignment says otherwise.
    void SetAnchor(std::uint16_t anchor) { anchor_ = anchor; }
    std::uint16_t anchor() const { return anchor_; }
    // Of the lines inside the box (style 0x31): one of anchor::Centre, Left and Right.
    void SetAlignment(std::uint16_t alignment) { alignment_ = alignment; }
    // The box. Without a width it is as wide as the text, and without a height
    // the lines are placed as if there were no box.
    void SetBox(float width, float height) { box_ = {width, height, 0.0f}; }
    const Vec3& box() const { return box_; }
    // Starts new lines at the box's edge (style 0x2E), `spacing` further apart.
    void SetWrap(bool wrap, float spacing = 0.0f) {
        wrap_ = wrap;
        spacing_ = spacing;
    }
    // Of the lines as drawn, without the box. Known even without a renderer.
    const Vec3& extent() const { return extent_; }

    void SetColour(const std::array<float, 4>& colour) { colour_ = colour; }
    // Style 0x39. The shade is the one in the resource.
    void SetShadow(const Vec3& offset) { shadow_ = offset; }
    void SetShadow(const Vec3& offset, float grey) {
        shadow_ = offset;
        shadow_grey_ = grey;
    }

    void FadeTo(float target, float duration_ms, const FrameClock& clock, Curve curve) override {
        alpha.MoveTo(target, duration_ms, clock, curve);
    }
    void Update(const FrameClock& clock) override;
    void DrawAt(DrawContext& context, const Vec3& at) const override;

    AnimatedValue alpha{1.0f};

private:
    void Release();

    std::u16string text_;
    float size_ = 0.0f;
    std::uint16_t anchor_ = 0;
    std::optional<std::uint16_t> alignment_;
    Vec3 box_, extent_;
    bool wrap_ = false;
    float spacing_ = 0.0f;
    std::array<float, 4> colour_{1.0f, 1.0f, 1.0f, 1.0f};
    std::optional<Vec3> shadow_;
    float shadow_grey_ = 0.0f;
    std::vector<TextSprite> lines_;
};

}  // namespace paf
