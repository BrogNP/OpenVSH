#include "paf/font.h"

#include "platform/path_resolver.h"

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H

#include <algorithm>
#include <cmath>
#include <format>
#include <stdexcept>
#include <vector>

namespace paf {
namespace {

PhFont* g_font = nullptr;

// Fontset 0x219 of libfont.sprx, which font 5 (0x6FB2F4) opens. 0x37867C picks
// font 5 for every language but Chinese while the theme keeps its default font.
constexpr const char* kFiles[] = {
    "/dev_flash/data/font/SCE-PS3-RD-R-LATIN2.TTF",
    "/dev_flash/data/font/SCE-PS3-NR-R-JPN.TTF",
    "/dev_flash/data/font/SCE-PS3-YG-R-KOR.TTF",
    "/dev_flash/data/font/SCE-PS3-NR-R-EXT.TTF",
    "/dev_flash/data/font/SCE-PS3-DH-R-CGB.TTF",
};

constexpr FT_UInt kMetricsSize = 64;  // 0x690068

int CeilTo64(FT_Pos value) { return static_cast<int>((value + 63) >> 6); }

void Check(FT_Error error, const char* what) {
    if (error) throw std::runtime_error(std::format("{} failed ({})", what, error));
}

}  // namespace

struct PhFont::Impl {
    struct Face {
        std::vector<std::uint8_t> file;  // FreeType reads from this
        FT_Face face;
    };
    FT_Library library = nullptr;
    std::vector<Face> faces;

    ~Impl() {
        for (const Face& face : faces) FT_Done_Face(face.face);
        if (library) FT_Done_FreeType(library);
    }

    FT_GlyphSlot Load(char16_t character) const {
        for (const Face& face : faces) {
            const FT_UInt index = FT_Get_Char_Index(face.face, character);
            if (!index) continue;
            // libfontFT 0x6CFC.
            Check(FT_Load_Glyph(face.face, index, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP),
                  "loading a glyph");
            return face.face->glyph;
        }
        return nullptr;
    }
};

PhFont::PhFont(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
PhFont::~PhFont() = default;

PhFont* PhFont::Current() { return g_font; }
void PhFont::SetCurrent(PhFont* font) { g_font = font; }

std::expected<std::unique_ptr<PhFont>, std::string> PhFont::Open(
    const platform::PathResolver& resolver) try {
    auto impl = std::make_unique<Impl>();
    Check(FT_Init_FreeType(&impl->library), "starting FreeType");
    FT_Pos top = 0;
    FT_Pos bottom = 0;
    for (const char* path : kFiles) {
        auto file = resolver.Read(path);
        if (!file) return std::unexpected(file.error());
        FT_Face face;
        if (const FT_Error error = FT_New_Memory_Face(impl->library, file->data(),
                                                      static_cast<FT_Long>(file->size()), 0, &face)) {
            return std::unexpected(std::format("{} is not a usable font ({})", path, error));
        }
        impl->faces.push_back({std::move(*file), face});
        Check(FT_Select_Charmap(face, FT_ENCODING_UNICODE), "choosing the Unicode map");
        Check(FT_Set_Pixel_Sizes(face, kMetricsSize, kMetricsSize), "setting the font size");
        const FT_Fixed scale = face->size->metrics.y_scale;
        top = std::max(top, FT_MulFix(face->bbox.yMax, scale));
        bottom = std::max(bottom, -FT_MulFix(face->bbox.yMin, scale));
    }
    std::unique_ptr<PhFont> font(new PhFont(std::move(impl)));
    // The firmware's table holds these at 64 pixels and multiplies by the size
    // to get 1/64 pixels (0x4054B0).
    font->ascent_ = static_cast<float>(top) / 64.0f / kMetricsSize;
    font->line_height_ = static_cast<float>(top + bottom) / 64.0f / kMetricsSize;
    return font;
} catch (const std::exception& error) {
    return std::unexpected(std::string(error.what()));
}

std::expected<TextImage, std::string> PhFont::DrawLine(std::u16string_view text, float size) try {
    if (!(size >= 1.0f && size <= 512.0f)) return std::unexpected("unreasonable text size");
    for (const Impl::Face& face : impl_->faces) {
        Check(FT_Set_Char_Size(face.face, 0, static_cast<FT_F26Dot6>(size * 64.0f), 0, 0),
              "setting the font size");
    }
    // 0x378C98, in 1/64 pixels.
    const int ascent = static_cast<int>(size * ascent_ * 64.0f);
    const int height = static_cast<int>(size * line_height_ * 64.0f);
    const int baseline = CeilTo64(ascent);
    const int rows = baseline + CeilTo64(height - ascent);

    // 0x393010. Each character starts where the previous advance ended; the
    // line ends at whichever reaches further, that advance or the last glyph.
    std::vector<int> pens;
    int pen = 0;
    int end = 0;
    for (const char16_t character : text) {
        pens.push_back(pen);
        const FT_GlyphSlot glyph = character < 0x20 ? nullptr : impl_->Load(character);
        end = pen;
        if (!glyph) continue;
        const int advance = static_cast<int>(glyph->advance.x);
        end = pen + std::max(advance, CeilTo64(glyph->metrics.width) * 64);
        pen += advance;
    }
    const int width = CeilTo64(std::max(pen, end));

    // The surface has a one pixel border at each side, and one more row.
    TextImage result;
    gfx::Image& image = result.image;
    image.width = static_cast<std::uint32_t>(width + 2);
    image.height = static_cast<std::uint32_t>(rows + 1);
    image.levels = 1;
    image.pixels.assign(std::size_t{4} * image.width * image.height, 0xFF);
    for (std::size_t i = 3; i < image.pixels.size(); i += 4) image.pixels[i] = 0;

    for (std::size_t i = 0; i < text.size(); ++i) {
        const FT_GlyphSlot glyph = text[i] < 0x20 ? nullptr : impl_->Load(text[i]);
        if (!glyph) continue;
        // Glyphs keep their position to 1/64 pixel, both ways (libfontFT 0x869C).
        const int x = pens[i] + 64;
        FT_Outline_Translate(&glyph->outline, x & 63, -(ascent & 63));
        Check(FT_Render_Glyph(glyph, FT_RENDER_MODE_NORMAL), "drawing a glyph");
        const FT_Bitmap& bitmap = glyph->bitmap;
        for (int row = 0; row < static_cast<int>(bitmap.rows); ++row) {
            const int to_y = (ascent >> 6) - glyph->bitmap_top + row;
            if (to_y < 0 || to_y >= static_cast<int>(image.height)) continue;
            for (int column = 0; column < static_cast<int>(bitmap.width); ++column) {
                const int to_x = (x >> 6) + glyph->bitmap_left + column;
                if (to_x < 0 || to_x >= static_cast<int>(image.width)) continue;
                // Overlapping glyphs keep the stronger coverage (0x4056D8).
                std::uint8_t& alpha =
                    image.pixels[(std::size_t{image.width} * to_y + to_x) * 4 + 3];
                alpha = std::max(alpha, bitmap.buffer[row * bitmap.pitch + column]);
            }
        }
    }
    // 0x38DAD0 and 0x39575C.
    result.centre = {static_cast<float>(image.width) / 2 - 1.0f -
                         std::round(static_cast<float>(width) * 0.5f),
                     static_cast<float>(baseline) - static_cast<float>(image.height) / 2, 0.0f};
    return result;
} catch (const std::exception& error) {
    return std::unexpected(std::string(error.what()));
}

}  // namespace paf
