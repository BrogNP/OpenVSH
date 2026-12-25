#include "paf/font.h"

#include "paf/log.h"
#include "platform/path_resolver.h"

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H
#include <zlib.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <map>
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

constexpr const char* kPictureFile = "/dev_flash/vsh/resource/imagefont.bin";  // 0x68E410

constexpr FT_UInt kMetricsSize = 64;  // 0x690068

int CeilTo64(FT_Pos value) { return static_cast<int>((value + 63) >> 6); }

// In 1/64 pixels; the width is rounded up to whole pixels.
struct Extent {
    int advance = 0, width = 0;
};

// Characters a line may end after, may not end with, and may not start with.
constexpr std::u16string_view kBreakAfter = u")}]!@#%^&*-=_+;:~,./<>?\t\n ";  // 0x6FB120
constexpr std::u16string_view kNoEnd =                                          // 0x6FB158
    u"\uFF40\u2018\u201C\uFF08\u3014\uFF3B\uFF5B\u3008\u300A\u300C\u300E\u3010\u00A9\u00AE"
    u"\u2122\u00A0\uFF0A({[$\\*";
constexpr std::u16string_view kNoStart =  // 0x6FB188
    u"\u3001\u3002\uFF0C\uFF0E\u30FB\uFF1A\uFF1B\u30FC\uFF1F\uFF01\u309B\u309C\u00B4\u30FD"
    u"\u30FE\u309D\u309E\u3003\u3005\u2026\u2025\u2019\u201D\uFF09\u3015\uFF3D\uFF5D\u3009"
    u"\u300B\u300D\u300F\u3011\u00A9\u00AE\u2122\u00A0\uFF0A)}].,?!:;*";

// Whether a line may end between two characters. 0x393370.
bool CanBreak(char16_t before, char16_t after) {
    const auto in = [](std::u16string_view set, char16_t c) {
        return set.find(c) != std::u16string_view::npos;
    };
    // Chinese, Japanese and Korean text breaks anywhere the tables allow.
    const bool ideographic = before >= 0x250 && !(before >= 0x386 && before < 0x500);
    if (ideographic ? in(kNoEnd, before) : !in(kBreakAfter, before)) return false;
    if (in(kNoStart, after)) return false;
    return before != u'.' || in(kBreakAfter, after);
}

void Check(FT_Error error, const char* what) {
    if (error) throw std::runtime_error(std::format("{} failed ({})", what, error));
}

// imagefont.bin: 0x01000000 | the number of pictures, where their table is, and the
// pictures as zlib streams. 0x380AF4 and 0x380950. All numbers are big endian.
class Pictures {
public:
    void Load(std::vector<std::uint8_t> file) {
        file_ = std::move(file);
        const std::size_t count = U32(0) & 0xFFFF, table = U32(4);
        for (std::size_t i = 0; i < count; ++i) {
            const std::size_t entry = table + i * 16;
            entries_[static_cast<char16_t>(U16(entry + 8))] = {
                .at = U32(entry), .packed = U16(entry + 4), .size = U16(entry + 6),
                .width = U16(entry + 10), .height = U16(entry + 12)};
        }
    }

    // Pixels across per pixel of height, or 0 if the character is not a picture. 0x392B48.
    float Shape(char16_t character) const {
        const bool range = (character >= 0xF400 && character < 0xF800) ||
                           (character >= 0xF880 && character < 0xF8C0);
        const auto found = range ? entries_.find(character) : entries_.end();
        if (found == entries_.end() || found->second.height == 0) return 0.0f;
        return static_cast<float>(found->second.width) / static_cast<float>(found->second.height);
    }

    // Only the first picture of those that move.
    std::shared_ptr<const gfx::Image> Get(char16_t character) {
        Entry& entry = entries_.at(character);
        if (entry.image) return entry.image;
        constexpr std::size_t kHeader = 6, kFrame = 12, kColours = 256;
        const auto info = Unpack(entry.at, entry.packed, entry.size);
        if (info.size() < kHeader) throw std::runtime_error("a picture in imagefont.bin is damaged");
        const std::size_t colours = kHeader + info[3] * kFrame;
        if (info[3] == 0 || info.size() < colours + kColours * 4) {
            throw std::runtime_error("a picture in imagefont.bin is damaged");
        }
        const std::size_t at = std::size_t{info[6]} << 24 | info[7] << 16 | info[8] << 8 | info[9];
        const auto indices = Unpack(at, std::size_t{info[10]} << 8 | info[11],
                                    std::size_t{entry.width} * entry.height);
        auto image = std::make_shared<gfx::Image>();
        image->width = entry.width;
        image->height = entry.height;
        image->pixels.reserve(indices.size() * 4);
        for (const std::uint8_t index : indices) {
            const std::uint8_t* const rgba = &info[colours + index * 4];
            image->pixels.insert(image->pixels.end(), {rgba[2], rgba[1], rgba[0], rgba[3]});
        }
        return entry.image = std::move(image);
    }

private:
    struct Entry {
        std::size_t at, packed, size;
        std::uint32_t width, height;
        std::shared_ptr<const gfx::Image> image{};
    };

    std::uint32_t U16(std::size_t at) const {
        if (at + 2 > file_.size()) throw std::runtime_error("imagefont.bin is too short");
        return static_cast<std::uint32_t>(file_[at] << 8 | file_[at + 1]);
    }
    std::uint32_t U32(std::size_t at) const { return U16(at) << 16 | U16(at + 2); }

    std::vector<std::uint8_t> Unpack(std::size_t at, std::size_t packed, std::size_t size) const {
        if (at > file_.size() || packed > file_.size() - at) {
            throw std::runtime_error("imagefont.bin is too short");
        }
        std::vector<std::uint8_t> data(size);
        uLongf length = static_cast<uLongf>(size);
        if (uncompress(data.data(), &length, file_.data() + at, static_cast<uLong>(packed)) != Z_OK ||
            length != size) {
            throw std::runtime_error("a picture in imagefont.bin is damaged");
        }
        return data;
    }

    std::vector<std::uint8_t> file_;
    std::map<char16_t, Entry> entries_;
};

}  // namespace

struct PhFont::Impl {
    struct Face {
        std::vector<std::uint8_t> file;  // FreeType reads from this
        FT_Face face;
    };
    FT_Library library = nullptr;
    std::vector<Face> faces;
    Pictures pictures;
    float size = 0.0f;  // of the text at the moment

    // A picture is as tall as the text size. 0x393010 and 0x393E9C.
    float PictureWidth(char16_t character) const { return pictures.Shape(character) * size; }

    ~Impl() {
        for (const Face& face : faces) FT_Done_Face(face.face);
        if (library) FT_Done_FreeType(library);
    }

    FT_GlyphSlot Load(char16_t character) const {
        if (character < 0x20) return nullptr;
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

    Extent Measure(char16_t character) const {
        if (const float width = PictureWidth(character); width > 0.0f) {
            return {static_cast<int>(width * 64.0f), static_cast<int>(width * 64.0f)};
        }
        const FT_GlyphSlot glyph = Load(character);
        if (!glyph) return {};
        return {static_cast<int>(glyph->advance.x), CeilTo64(glyph->metrics.width) * 64};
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
    if (auto file = resolver.Read(kPictureFile)) {
        impl->pictures.Load(std::move(*file));
    } else {
        Log("font: {}", file.error());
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

void PhFont::SetSize(float size) {
    if (!(size >= 1.0f && size <= 512.0f)) throw std::runtime_error("unreasonable text size");
    impl_->size = size;
    for (const Impl::Face& face : impl_->faces) {
        Check(FT_Set_Char_Size(face.face, 0, static_cast<FT_F26Dot6>(size * 64.0f), 0, 0),
              "setting the font size");
    }
}

// The upper edge of text whose first baseline is at 0. 0x38DAD0.
float PhFont::BaselineTop(float size) const {
    return static_cast<float>(CeilTo64(static_cast<int>(size * ascent_ * 64.0f)));
}

// `top` is the upper edge relative to the text's position. SetSize must have
// been called.
TextImage PhFont::DrawAt(std::u16string_view text, float size, std::uint16_t alignment, float top) {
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
        const Extent extent = impl_->Measure(character);
        end = pen + std::max(extent.advance, extent.width);
        pen += extent.advance;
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
        if (const float across = impl_->PictureWidth(text[i]); across > 0.0f) {
            result.pictures.push_back({impl_->pictures.Get(text[i]),
                                       {static_cast<float>(pens[i]) / 64.0f + across * 0.5f, 0.0f, 0.0f},
                                       {across, size, 0.0f}});
            continue;
        }
        const FT_GlyphSlot glyph = impl_->Load(text[i]);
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
    const int side = alignment & 0x0F;
    const float left = side == anchor::Left    ? 0.0f
                       : side == anchor::Right ? -static_cast<float>(width)
                                               : -std::round(static_cast<float>(width) * 0.5f);
    result.centre = {left - 1.0f + static_cast<float>(image.width) / 2,
                     top - static_cast<float>(image.height) / 2, 0.0f};
    // In the middle of the line's height, 0x394ECC.
    for (TextPicture& picture : result.pictures) {
        picture.centre.x += left;
        picture.centre.y = result.centre.y;
    }
    return result;
}

namespace {

// 0x408544, for a blur that reaches kHalf pixels of the smaller image.
template <int kHalf>
gfx::Image Blur(const gfx::Image& line, float gain, std::uint8_t colour) {
    constexpr int kTaps = 2 * kHalf + 1;
    // 0x407440. Shifted so that the outermost weights are 0.
    std::array<float, kTaps> weights;
    for (int i = 0; i < kTaps; ++i) {
        const float t = static_cast<float>(i - kHalf) * 2.355f / static_cast<float>(kHalf);
        weights[i] = std::exp(t * t / -0.56f) * 2.5f / std::sqrt(6.36158561706543f);
    }
    const float end = weights[0];
    float sum = 0.0f;
    for (float& weight : weights) sum += weight -= end;
    for (float& weight : weights) weight /= sum;

    // 0x407928: each pixel is the mean of four, counting those outside as 0.
    const int from_width = static_cast<int>(line.width);
    const int from_height = static_cast<int>(line.height);
    const int half_width = (from_width + 1) / 2;
    const int half_height = (from_height + 1) / 2;
    const int width = half_width + 2 * kHalf;
    const int height = half_height + 2 * kHalf;
    const auto coverage = [&](int x, int y) -> int {
        if (x >= from_width || y >= from_height) return 0;
        return line.pixels[(std::size_t{line.width} * y + x) * 4 + 3];
    };
    std::vector<float> pixels(std::size_t(width) * height);
    for (int y = 0; y < half_height; ++y) {
        for (int x = 0; x < half_width; ++x) {
            const int total = coverage(2 * x, 2 * y) + coverage(2 * x + 1, 2 * y) +
                              coverage(2 * x, 2 * y + 1) + coverage(2 * x + 1, 2 * y + 1);
            pixels[std::size_t(width) * (y + kHalf) + x + kHalf] = static_cast<float>(total / 4);
        }
    }

    // 0x407D7C, along rows and then columns.
    const auto blur = [&](int step_x, int step_y) {
        std::vector<float> result(pixels.size());
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                float total = 0.0f;
                for (int i = 0; i < kTaps; ++i) {
                    const int from_x = x + (i - kHalf) * step_x;
                    const int from_y = y + (i - kHalf) * step_y;
                    if (from_x < 0 || from_x >= width || from_y < 0 || from_y >= height) continue;
                    total += weights[i] * pixels[std::size_t(width) * from_y + from_x];
                }
                result[std::size_t(width) * y + x] = total;
            }
        }
        pixels = std::move(result);
    };
    blur(1, 0);
    blur(0, 1);

    gfx::Image blurred{static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), 1,
                       {}};
    blurred.pixels.resize(pixels.size() * 4);
    for (std::size_t i = 0; i < pixels.size(); ++i) {
        const auto value = static_cast<std::uint8_t>(std::clamp(pixels[i] * gain, 0.0f, 255.0f));
        const std::uint8_t rgb = std::max(value, colour);
        std::ranges::copy(std::array{rgb, rgb, rgb, value}, blurred.pixels.begin() + i * 4);
    }
    return blurred;
}

}  // namespace

// 0x3943A4 asks for 49 and 19 pixels of the line, which are 25 and 11 of the half size.
gfx::Image MakeTextGlow(const gfx::Image& line) { return Blur<12>(line, 4.0f, 0xFF); }
gfx::Image MakeTextShadow(const gfx::Image& line) { return Blur<5>(line, 1.0f, 0x00); }

std::expected<TextImage, std::string> PhFont::DrawLine(std::u16string_view text, float size) try {
    SetSize(size);
    return DrawAt(text, size, anchor::Centre | anchor::Baseline, BaselineTop(size));
} catch (const std::exception& error) {
    return std::unexpected(std::string(error.what()));
}

// 0x393010, for left aligned text (style 0x31 = 1) with styles 0x2E and 0x30 on.
std::expected<std::vector<std::u16string>, std::string> PhFont::BreakLines(
    std::u16string_view text, float size, float width) try {
    SetSize(size);
    const int limit = static_cast<int>(std::ceil(width)) * 64;  // 0x38F4A0
    const auto at = [&](std::size_t i) { return i < text.size() ? text[i] : u'\0'; };
    std::vector<std::u16string> lines;
    std::size_t start = 0;
    while (start < text.size()) {
        std::size_t end = start;
        int pen = 0;
        bool full = false;
        for (; end < text.size() && text[end] != u'\n'; ++end) {
            const Extent extent = impl_->Measure(text[end]);
            if (limit && limit < pen + extent.width) {
                full = true;
                break;
            }
            pen += extent.advance;
        }
        if (full) {
            std::size_t at_break = end;
            while (at_break > start && !CanBreak(at(at_break - 1), at(at_break))) --at_break;
            // Without a place to break, the line is simply cut. The firmware would
            // give up on a box narrower than one character; we use one.
            end = at_break > start ? at_break : std::max(end, start + 1);
        }
        lines.emplace_back(text.substr(start, end - start));
        while (at(end) == u' ') ++end;
        start = at(end) == u'\n' ? end + 1 : end;
    }
    return lines;
} catch (const std::exception& error) {
    return std::unexpected(std::string(error.what()));
}

std::expected<std::vector<TextImage>, std::string> PhFont::DrawLines(std::u16string_view text,
                                                                     const TextStyle& style) try {
    const auto lines = BreakLines(text, style.size, style.wrap_width);
    if (!lines) return std::unexpected(lines.error());
    // Lines are one text size apart, not one line height (0x38F4A0, 0x37B998).
    const float pitch = style.size + style.line_spacing;
    const int vertical = style.anchor & 0xF0;
    float top = vertical == anchor::Baseline ? BaselineTop(style.size) : 0.0f;
    if (vertical == anchor::Middle) {
        const float height = pitch * static_cast<float>(lines->size()) - style.line_spacing;
        top = std::round(std::ceil(height) * 0.5f);  // 0x38F150 rounds it up first
    }
    if (vertical == anchor::Bottom) {
        top = std::ceil(pitch * static_cast<float>(lines->size()) - style.line_spacing);
    }
    std::vector<TextImage> images;
    for (const std::u16string& line : *lines) {
        images.push_back(DrawAt(line, style.size, style.anchor, top));
        top -= pitch;
    }
    return images;
} catch (const std::exception& error) {
    return std::unexpected(std::string(error.what()));
}

}  // namespace paf
