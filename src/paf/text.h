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
};
// Empty if there is no renderer, as in the tests.
std::optional<TextSprite> MakeTextSprite(const TextImage& line, bool with_glow);
void ReleaseTextSprite(const TextSprite& sprite);

// `centre` is where the text's own image is, or for the shadow where it falls.
void DrawTextShadow(DrawContext& context, const TextSprite& sprite, const Vec3& centre,
                    float scale, float grey);
void DrawTextGlow(DrawContext& context, const TextSprite& sprite, const Vec3& centre, float scale,
                  float alpha);

// A widget that shows text. vsh.elf: paf::PhText.
class PAF_API PhText : public PhWidget {
public:
    PhText(const Rco::Node& node, const LayoutTable& table);
    explicit PhText(std::string name) : PhWidget(std::move(name)) {}
    ~PhText() override;

    const std::u16string& text() const { return text_; }
    void SetText(std::u16string text);
    float size() const { return size_; }
    void SetSize(float size) { size_ = size; }
    void SetAnchor(std::uint16_t anchor) { anchor_ = anchor; }
    // Style 0x39. The shade is the one in the resource.
    void SetShadow(const Vec3& offset) { shadow_ = offset; }

    void Update(const FrameClock& clock) override;
    void DrawAt(DrawContext& context, const Vec3& at) const override;

    AnimatedValue alpha{1.0f};

private:
    void Release();

    std::u16string text_;
    float size_ = 0.0f;
    std::uint16_t anchor_ = 0;
    std::array<float, 4> colour_{1.0f, 1.0f, 1.0f, 1.0f};
    std::optional<Vec3> shadow_;
    float shadow_grey_ = 0.0f;
    std::vector<TextSprite> lines_;
};

}  // namespace paf
