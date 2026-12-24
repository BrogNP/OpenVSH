#include "paf/png.h"

#include <zlib.h>

#include <algorithm>
#include <cstdlib>
#include <string_view>
#include <vector>

namespace paf {
namespace {

constexpr std::uint8_t kSignature[] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
constexpr std::uint32_t kMaxSize = 8192;

enum Colour : std::uint8_t { Grey = 0, Rgb = 2, Palette = 3, GreyAlpha = 4, Rgba = 6 };

std::uint32_t U32(std::span<const std::uint8_t> data, std::size_t at) {
    return std::uint32_t(data[at]) << 24 | data[at + 1] << 16 | data[at + 2] << 8 | data[at + 3];
}

int Channels(std::uint8_t colour) {
    switch (colour) {
        case Grey: case Palette: return 1;
        case GreyAlpha: return 2;
        case Rgb: return 3;
        case Rgba: return 4;
        default: return 0;
    }
}

int Paeth(int a, int b, int c) {
    const int p = a + b - c;
    const int pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
    return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

// Undoes each row's filter in place. A row is a filter byte, then its pixels.
bool Unfilter(std::vector<std::uint8_t>& data, std::size_t row_size, std::size_t rows,
              std::size_t pixel) {
    for (std::size_t y = 0; y < rows; ++y) {
        std::uint8_t* const row = &data[y * (row_size + 1) + 1];
        const std::uint8_t* const above = y ? row - (row_size + 1) : nullptr;
        for (std::size_t x = 0; x < row_size; ++x) {
            const int a = x >= pixel ? row[x - pixel] : 0;
            const int b = above ? above[x] : 0;
            const int c = above && x >= pixel ? above[x - pixel] : 0;
            int add = 0;
            switch (row[-1]) {
                case 0: break;
                case 1: add = a; break;
                case 2: add = b; break;
                case 3: add = (a + b) / 2; break;
                case 4: add = Paeth(a, b, c); break;
                default: return false;
            }
            row[x] = static_cast<std::uint8_t>(row[x] + add);
        }
    }
    return true;
}

}  // namespace

std::expected<gfx::Image, std::string> ReadPng(std::span<const std::uint8_t> file) {
    if (file.size() < 8 || !std::ranges::equal(file.first(8), kSignature)) {
        return std::unexpected("not a PNG");
    }
    gfx::Image image;
    std::uint8_t colour = 0;
    std::vector<std::uint8_t> packed;
    std::span<const std::uint8_t> palette, palette_alpha;
    for (std::size_t at = 8; file.size() - at >= 12;) {
        const std::size_t size = U32(file, at);
        if (size > file.size() - at - 12) return std::unexpected("PNG chunk is cut short");
        const std::string_view type(reinterpret_cast<const char*>(&file[at + 4]), 4);
        const auto data = file.subspan(at + 8, size);
        if (type == "IHDR") {
            if (size < 13) return std::unexpected("PNG header is cut short");
            image.width = U32(data, 0);
            image.height = U32(data, 4);
            colour = data[9];
            if (data[8] != 8 || data[12] != 0 || !Channels(colour)) {
                return std::unexpected("PNG format is not supported");
            }
        } else if (type == "PLTE") {
            palette = data;
        } else if (type == "tRNS") {
            palette_alpha = data;
        } else if (type == "IDAT") {
            packed.insert(packed.end(), data.begin(), data.end());
        } else if (type == "IEND") {
            break;
        }
        at += size + 12;
    }
    if (!image.width || !image.height || image.width > kMaxSize || image.height > kMaxSize) {
        return std::unexpected("PNG has a bad size");
    }

    const std::size_t channels = Channels(colour);
    const std::size_t row_size = image.width * channels;
    std::vector<std::uint8_t> data((row_size + 1) * image.height);
    uLongf unpacked = static_cast<uLongf>(data.size());
    if (uncompress(data.data(), &unpacked, packed.data(), static_cast<uLong>(packed.size())) != Z_OK ||
        unpacked != data.size() || !Unfilter(data, row_size, image.height, channels)) {
        return std::unexpected("PNG data is damaged");
    }

    image.pixels.reserve(std::size_t(image.width) * image.height * 4);
    for (std::size_t y = 0; y < image.height; ++y) {
        const std::uint8_t* p = &data[y * (row_size + 1) + 1];
        for (std::size_t x = 0; x < image.width; ++x, p += channels) {
            std::uint8_t r = p[0], g = p[0], b = p[0], a = 255;
            if (colour == Palette) {
                const std::size_t i = p[0];
                if (i * 3 + 2 >= palette.size()) return std::unexpected("PNG palette is too short");
                r = palette[i * 3];
                g = palette[i * 3 + 1];
                b = palette[i * 3 + 2];
                if (i < palette_alpha.size()) a = palette_alpha[i];
            } else if (channels >= 3) {
                g = p[1];
                b = p[2];
                if (channels == 4) a = p[3];
            } else if (channels == 2) {
                a = p[1];
            }
            image.pixels.insert(image.pixels.end(), {b, g, r, a});
        }
    }
    return image;
}

}  // namespace paf
