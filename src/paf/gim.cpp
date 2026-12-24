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

// Blocks: type u16, unused u16, size u32, next u32, data u32. Types 2 and 3
// contain other blocks; 4 is an image.
gfx::Image ReadImage(Bytes block) {
    const Bytes data = block.subspan(std::min<std::size_t>(Read(block, 0x0C, 4), block.size()));
    const std::uint32_t format = Read(data, 0x04, 2);
    const std::uint32_t order = Read(data, 0x06, 2);
    gfx::Image image{Read(data, 0x08, 2), Read(data, 0x0A, 2), 1, {}};
    if (format != 3 || order != 0) {
        throw std::runtime_error(std::format("unsupported GIM format {} order {}", format, order));
    }
    if (image.width == 0 || image.width > 4096 || image.height == 0 || image.height > 4096) {
        throw std::runtime_error("unreasonable GIM size");
    }
    // The first entry of the offset table is the first level.
    const std::size_t table = Read(data, 0x18, 4);
    const std::size_t start = Read(data, table, 4);
    const std::size_t row = std::size_t{image.width} * 4;
    const std::size_t align = std::max(Read(data, 0x0E, 2), 1u);
    const std::size_t pitch = (row + align - 1) / align * align;
    if (start > data.size() || data.size() - start < pitch * (image.height - 1) + row) {
        throw std::runtime_error("the GIM is cut short");
    }
    image.pixels.resize(row * image.height);
    for (std::size_t y = 0; y < image.height; ++y) {
        const std::uint8_t* const from = data.data() + start + y * pitch;
        std::uint8_t* const to = image.pixels.data() + y * row;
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
