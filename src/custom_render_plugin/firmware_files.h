#pragma once

#include "cxml/qrc.h"
#include "gfx/image.h"
#include "gfx/renderer.h"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

// Reading the plugin's archives. All of these throw std::runtime_error.
namespace custom_render {

using Bytes = std::vector<std::uint8_t>;

cxml::Qrc OpenArchive(const char* path);
const Bytes& Need(const cxml::Qrc& qrc, std::string_view name);

// Pixels keep the order of the file's rows.
gfx::Image ReadDds(const Bytes& file);  // uncompressed, 32 bits, with mipmaps
gfx::Image ReadBmp(const Bytes& file);  // 8 bits with a palette, turned top row first
gfx::Image ReadTga(const Bytes& file);  // uncompressed, 24 or 32 bits

gfx::TextureId Upload(gfx::Renderer& renderer, const gfx::Image& image);

}  // namespace custom_render
