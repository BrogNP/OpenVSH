#pragma once

#include "gfx/image.h"
#include "paf/export.h"

#include <cstdint>
#include <expected>
#include <span>
#include <string>

namespace paf {

// Decodes a big-endian GIM. Only 32-bit linear images are supported.
PAF_API std::expected<gfx::Image, std::string> ReadGim(std::span<const std::uint8_t> file);

}  // namespace paf
