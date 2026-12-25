#pragma once

#include "gfx/image.h"
#include "paf/export.h"
#include "paf/widget.h"

#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace platform {
class PathResolver;
}

namespace paf {

// A character that is a picture in its own colours, such as a button of the controller.
struct TextPicture {
    std::shared_ptr<const gfx::Image> image;
    Vec3 centre, size;  // like the line's
};

// One line of text: white, with the glyph coverage as alpha.
struct TextImage {
    gfx::Image image;
    Vec3 centre;  // of the image, relative to the text's position, y up
    std::vector<TextPicture> pictures{};
};

// The glow behind a line of text: a blurred copy at half the resolution, with
// room around it. vsh.elf: 0x408544.
PAF_API gfx::Image MakeTextGlow(const gfx::Image& line);
// The shadow under a line, made the same way with a smaller blur. Every channel
// holds the coverage, since shadows are subtracted from the picture.
PAF_API gfx::Image MakeTextShadow(const gfx::Image& line);

// How the glow pulses: 0x39D8B4.
inline constexpr float kGlowMs = 600.0f;  // from dimmest to brightest
inline constexpr float kGlowDimmest = 0.30f;
inline constexpr float kGlowRange = 0.38f;

struct TextStyle {
    float size;  // in pixels
    std::uint16_t anchor = anchor::Centre | anchor::Baseline;
    // Starts new lines so that text fits this width, if not 0.
    float wrap_width = 0.0f;
    float line_spacing = 0.0f;  // added to the text size
};

// The system font: several TrueType files, searched in order for each
// character. The firmware rasterises with FreeType, without hinting, and so do
// we. Buttons and the like are pictures from imagefont.bin.
// vsh.elf: PhFont 0x37A0D8, PhSText 0x390850; see docs/research/text.md.
// Main thread only.
class PAF_API PhFont {
public:
    static std::expected<std::unique_ptr<PhFont>, std::string> Open(
        const platform::PathResolver& resolver);
    ~PhFont();
    PhFont(const PhFont&) = delete;
    PhFont& operator=(const PhFont&) = delete;

    // The system font, or null. Set once at startup; it must outlive the views.
    static PhFont* Current();
    static void SetCurrent(PhFont* font);

    // Pixels per pixel of text size, from the tallest and deepest characters.
    float ascent() const { return ascent_; }
    float line_height() const { return line_height_; }

    // Draws one line, centred on its position.
    std::expected<TextImage, std::string> DrawLine(std::u16string_view text, float size);
    // Draws text as separate lines, top first. Empty text has none.
    std::expected<std::vector<TextImage>, std::string> DrawLines(std::u16string_view text,
                                                                 const TextStyle& style);
    // The text of each line when wrapped to `width` pixels.
    std::expected<std::vector<std::u16string>, std::string> BreakLines(std::u16string_view text,
                                                                       float size, float width);

private:
    struct Impl;
    explicit PhFont(std::unique_ptr<Impl> impl);

    void SetSize(float size);  // throws
    TextImage DrawAt(std::u16string_view line, float size, std::uint16_t alignment, float top);
    float BaselineTop(float size) const;

    std::unique_ptr<Impl> impl_;
    float ascent_ = 0.0f;
    float line_height_ = 0.0f;
};

}  // namespace paf
