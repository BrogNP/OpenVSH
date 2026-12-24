#pragma once

#include <cstdint>
#include <vector>

namespace gfx {

// Every level as tightly packed B, G, R, A, largest first.
struct Image {
    std::uint32_t width = 0, height = 0, levels = 1;
    std::vector<std::uint8_t> pixels;
};

}  // namespace gfx
