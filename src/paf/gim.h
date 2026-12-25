#pragma once

#include "gfx/image.h"
#include "paf/export.h"

#include <cstdint>
#include <expected>
#include <span>
#include <string>

namespace paf {

// Decodes a big-endian GIM: 32-bit colours, 8-bit opacities or DXT, all linear.
PAF_API std::expected<gfx::Image, std::string> ReadGim(std::span<const std::uint8_t> file);

}  // namespace paf
