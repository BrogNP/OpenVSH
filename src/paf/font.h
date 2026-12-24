#pragma once

#include "gfx/image.h"
#include "paf/export.h"
#include "paf/widget.h"

#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <string_view>

namespace platform {
class PathResolver;
}

namespace paf {

// One line of text: white, with the glyph coverage as alpha.
struct TextImage {
    gfx::Image image;
    // Centre of the image relative to the text's position, y up. The position is
    // on the baseline, half way along the text.
    Vec3 centre;
};

// The system font: several TrueType files, searched in order for each
// character. The firmware rasterises with FreeType, without hinting, and so do
// we. vsh.elf: PhFont 0x37A0D8, PhSText 0x390850; see docs/research/text.md.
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

    // Draws one line, centred on its position (styles 0x12 and 0x13 = 0x30).
    // `size` is in pixels.
    std::expected<TextImage, std::string> DrawLine(std::u16string_view text, float size);

private:
    struct Impl;
    explicit PhFont(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> impl_;
    float ascent_ = 0.0f;
    float line_height_ = 0.0f;
};

}  // namespace paf
