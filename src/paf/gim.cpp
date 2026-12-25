#include "paf/gim.h"

#include <algorithm>
#include <cstring>
#include <format>
#include <stdexcept>

namespace paf {
namespace {

using Bytes = std::span<const std::uint8_t>;

std::uint32_t Read(Bytes data, std::size_t offset, int size) {
    if (offset + size > data.size()) throw std::runtime_error("the GIM is cut short");
    std::uint32_t value = 0;
    for (int i = 0; i < size; ++i) value = value << 8 | data[offset + i];
    return value;
}

constexpr std::uint32_t kRgba = 3, kMask = 5, kDxt1 = 8, kDxt3 = 9, kDxt5 = 10;

// Four colours or eight opacities, evenly spaced between two.
int Mix(int a, int b, int step, int steps) { return ((steps - step) * a + step * b) / steps; }

// Everything in a block is little-endian.
std::uint64_t ReadLittle(const std::uint8_t* data, int bytes) {
    std::uint64_t value = 0;
    for (int i = bytes; i-- > 0;) value = value << 8 | data[i];
    return value;
}

using Pixels = std::uint8_t[16][4];

// The colours of a 4x4 block: two ends and then a number for every pixel. Only DXT1
// can have three colours and a transparent black, when the first end is not the larger.
void DecodeColours(const std::uint8_t* block, bool may_have_hole, Pixels& pixels) {
    int colours[4][4];
    std::uint64_t ends[2];
    for (int i = 0; i < 2; ++i) {
        const auto packed = static_cast<int>(ends[i] = ReadLittle(block + 2 * i, 2));
        colours[i][0] = (packed & 31) * 255 / 31;
        colours[i][1] = (packed >> 5 & 63) * 255 / 63;
        colours[i][2] = (packed >> 11) * 255 / 31;
        colours[i][3] = colours[2][3] = colours[3][3] = 255;
    }
    const bool hole = may_have_hole && ends[0] <= ends[1];
    for (int c = 0; c < 3; ++c) {
        colours[2][c] = Mix(colours[0][c], colours[1][c], 1, hole ? 2 : 3);
        colours[3][c] = hole ? 0 : Mix(colours[0][c], colours[1][c], 2, 3);
    }
    if (hole) colours[3][3] = 0;
    const std::uint64_t colour_of = ReadLittle(block + 4, 4);
    for (int i = 0; i < 16; ++i) {
        const int* const colour = colours[colour_of >> (2 * i) & 3];
        for (int c = 0; c < 4; ++c) pixels[i][c] = static_cast<std::uint8_t>(colour[c]);
    }
}

// One 4x4 block. DXT3 and DXT5 put 8 bytes of opacities before the colours: 4 bits
// for every pixel, or two ends and a number for every pixel.
void DecodeBlock(std::uint32_t format, const std::uint8_t* block, Pixels& pixels) {
    if (format == kDxt1) return DecodeColours(block, true, pixels);
    DecodeColours(block + 8, false, pixels);
    if (format == kDxt3) {
        const std::uint64_t opacity_of = ReadLittle(block, 8);
        for (int i = 0; i < 16; ++i) {
            pixels[i][3] = static_cast<std::uint8_t>((opacity_of >> (4 * i) & 15) * 17);
        }
        return;
    }
    int opacities[8] = {block[0], block[1], 0, 0, 0, 0, 0, 255};
    const int between = opacities[0] > opacities[1] ? 6 : 4;
    for (int i = 1; i <= between; ++i) {
        opacities[1 + i] = Mix(opacities[0], opacities[1], i, between + 1);
    }
    const std::uint64_t opacity_of = ReadLittle(block + 2, 6);
    for (int i = 0; i < 16; ++i) {
        pixels[i][3] = static_cast<std::uint8_t>(opacities[opacity_of >> (3 * i) & 7]);
    }
}

// Blocks: type u16, unused u16, size u32, next u32, data u32. Types 2 and 3
// contain other blocks; 4 is an image.
gfx::Image ReadImage(Bytes block) {
    const Bytes data = block.subspan(std::min<std::size_t>(Read(block, 0x0C, 4), block.size()));
    const std::uint32_t format = Read(data, 0x04, 2);
    const std::uint32_t order = Read(data, 0x06, 2);
    gfx::Image image{Read(data, 0x08, 2), Read(data, 0x0A, 2), 1, {}};
    const bool blocks = format == kDxt1 || format == kDxt3 || format == kDxt5;
    if ((format != kRgba && format != kMask && !blocks) || order != 0) {
        throw std::runtime_error(std::format("unsupported GIM format {} order {}", format, order));
    }
    if (image.width == 0 || image.width > 4096 || image.height == 0 || image.height > 4096) {
        throw std::runtime_error("unreasonable GIM size");
    }
    // The first entry of the offset table is the first level.
    const std::size_t table = Read(data, 0x18, 4);
    const std::size_t start = Read(data, table, 4);
    const std::size_t row = std::size_t{image.width} * 4;
    if (blocks) {
        const std::size_t size = format == kDxt1 ? 8 : 16;
        const std::size_t across = (image.width + 3) / 4, down = (image.height + 3) / 4;
        if (start > data.size() || data.size() - start < across * down * size) {
            throw std::runtime_error("the GIM is cut short");
        }
        image.pixels.resize(row * image.height);
        for (std::size_t i = 0; i < across * down; ++i) {
            Pixels pixels;
            DecodeBlock(format, data.data() + start + i * size, pixels);
            for (std::size_t p = 0; p < 16; ++p) {
                const std::size_t x = i % across * 4 + p % 4, y = i / across * 4 + p / 4;
                if (x >= image.width || y >= image.height) continue;
                std::memcpy(image.pixels.data() + y * row + x * 4, pixels[p], 4);
            }
        }
        return image;
    }
    const std::size_t align = std::max(Read(data, 0x0E, 2), 1u);
    // A mask has only opacities, one byte each. The widget gives it its colour.
    const std::size_t used = format == kMask ? image.width : row;
    const std::size_t pitch = (used + align - 1) / align * align;
    if (start > data.size() || data.size() - start < pitch * (image.height - 1) + used) {
        throw std::runtime_error("the GIM is cut short");
    }
    image.pixels.resize(row * image.height);
    for (std::size_t y = 0; y < image.height; ++y) {
        const std::uint8_t* const from = data.data() + start + y * pitch;
        std::uint8_t* const to = image.pixels.data() + y * row;
        if (format == kMask) {
            for (std::size_t x = 0; x < image.width; ++x) {
                std::memset(to + 4 * x, 0xFF, 3);
                to[4 * x + 3] = from[x];
            }
            continue;
        }
        for (std::size_t x = 0; x < row; x += 4) {  // R, G, B, A
            to[x] = from[x + 2];
            to[x + 1] = from[x + 1];
            to[x + 2] = from[x];
            to[x + 3] = from[x + 3];
        }
    }
    return image;
}

}  // namespace

std::expected<gfx::Image, std::string> ReadGim(Bytes file) try {
    if (file.size() < 16 || std::memcmp(file.data(), ".GIM1.00", 8) != 0) {
        return std::unexpected("not a big-endian GIM");
    }
    for (std::size_t at = 16; at < file.size();) {
        const Bytes block = file.subspan(at);
        const std::uint32_t type = Read(block, 0, 2);
        if (type == 4) return ReadImage(block);
        // Step into containers, over anything else.
        const std::uint32_t step = Read(block, type == 2 || type == 3 ? 0x0C : 0x04, 4);
        if (step < 16) return std::unexpected("damaged GIM");
        at += step;
    }
    return std::unexpected("the GIM has no image");
} catch (const std::exception& error) {
    return std::unexpected(std::string(error.what()));
}

}  // namespace paf
