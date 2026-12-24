#pragma once

#include "gfx/image.h"
#include "paf/export.h"

#include <cstdint>
#include <expected>
#include <span>
#include <string>

namespace paf {

// Reads the kinds of PNG the firmware ships: 8 bits per channel, not
// interlaced. The firmware uses paf::Image for these.
PAF_API std::expected<gfx::Image, std::string> ReadPng(std::span<const std::uint8_t> file);

}  // namespace paf
