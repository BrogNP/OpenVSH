#include "custom_render_plugin/firmware_files.h"

#include "platform/path_resolver.h"

#include <algorithm>
#include <format>
#include <stdexcept>

namespace custom_render {
namespace {

std::uint32_t Le32(const Bytes& data, std::size_t offset) {
    if (offset + 4 > data.size()) throw std::runtime_error("the file is too short");
    return data[offset] | data[offset + 1] << 8 | data[offset + 2] << 16 |
           std::uint32_t{data[offset + 3]} << 24;
}

}  // namespace

cxml::Qrc OpenArchive(const char* path) {
    const platform::PathResolver* const resolver = platform::PathResolver::Current();
    if (!resolver) throw std::runtime_error("no firmware folder");
    const auto file = resolver->Read(path);
    if (!file) throw std::runtime_error(file.error());
    auto qrc = cxml::Qrc::Parse(*file);
    if (!qrc) throw std::runtime_error(std::format("{}: {}", path, qrc.error()));
    return std::move(*qrc);
}

const Bytes& Need(const cxml::Qrc& qrc, std::string_view name) {
    const Bytes* const file = qrc.Find(name);
    if (!file) throw std::runtime_error(std::format("{} is missing", name));
    return *file;
}

// Every texture here is an uncompressed DDS stored as B, G, R, A.
gfx::Image ReadDds(const Bytes& file) {
    constexpr std::size_t kHeader = 128;
    if (Le32(file, 0) != 0x20534444 || Le32(file, 0x58) != 32 || Le32(file, 0x5C) != 0x00FF0000) {
        throw std::runtime_error("unexpected DDS format");
    }
    gfx::Image image{Le32(file, 0x10), Le32(file, 0x0C), std::max(Le32(file, 0x1C), 1u), {}};
    if (image.width == 0 || image.width > 4096 || image.height == 0 || image.height > 4096 ||
        image.levels > 13) {
        throw std::runtime_error("unreasonable DDS size");
    }
    std::size_t size = 0;
    for (std::uint32_t i = 0; i < image.levels; ++i) {
        size += std::size_t{4} * std::max(image.width >> i, 1u) * std::max(image.height >> i, 1u);
    }
    if (file.size() < kHeader + size) throw std::runtime_error("the DDS is cut short");
    image.pixels.assign(file.begin() + kHeader, file.begin() + kHeader + size);
    return image;
}

// An 8-bit BMP with a palette, stored bottom row first.
gfx::Image ReadBmp(const Bytes& file) {
    const std::uint32_t data = Le32(file, 0x0A);
    gfx::Image image{Le32(file, 0x12), Le32(file, 0x16), 1, {}};
    if (file[0] != 'B' || file[1] != 'M' || (Le32(file, 0x1C) & 0xFFFF) != 8 ||
        Le32(file, 0x1E) != 0 || image.width == 0 || image.width > 256 || image.height == 0 ||
        image.height > 256) {
        throw std::runtime_error("unexpected BMP format");
    }
    const std::size_t palette = std::size_t{0x0E} + Le32(file, 0x0E);
    const std::size_t pitch = (image.width + 3) & ~3u;
    for (std::uint32_t y = image.height; y-- > 0;) {
        for (std::uint32_t x = 0; x < image.width; ++x) {
            const std::size_t at = data + y * pitch + x;
            if (at >= file.size()) throw std::runtime_error("the BMP is cut short");
            const std::uint32_t colour = Le32(file, palette + std::size_t{file[at]} * 4);
            for (int shift = 0; shift < 32; shift += 8) {
                image.pixels.push_back(static_cast<std::uint8_t>(colour >> shift));
            }
        }
    }
    return image;
}

gfx::Image ReadTga(const Bytes& file) {
    constexpr std::size_t kHeader = 18;
    if (file.size() < kHeader || file[0] != 0 || file[1] != 0 || file[2] != 2 ||
        (file[16] != 24 && file[16] != 32)) {
        throw std::runtime_error("unexpected TGA format");
    }
    gfx::Image image{file[12] | std::uint32_t{file[13]} << 8,
                     file[14] | std::uint32_t{file[15]} << 8, 1, {}};
    const std::size_t step = file[16] / 8;
    const std::size_t count = std::size_t{image.width} * image.height;
    if (count == 0 || file.size() < kHeader + count * step) {
        throw std::runtime_error("the TGA is cut short");
    }
    image.pixels.reserve(count * 4);
    for (std::size_t i = 0; i < count; ++i) {
        const std::uint8_t* const texel = &file[kHeader + i * step];
        image.pixels.insert(image.pixels.end(), {texel[0], texel[1], texel[2],
                                                 step == 4 ? texel[3] : std::uint8_t{255}});
    }
    return image;
}

gfx::TextureId Upload(gfx::Renderer& renderer, const gfx::Image& image) {
    return renderer.CreateTexture(image.width, image.height, image.levels, image.pixels);
}

}  // namespace custom_render
