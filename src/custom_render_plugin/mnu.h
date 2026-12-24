#pragma once

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace custom_render {

struct MnuValue {
    std::string_view name;
    float value;
};

// The "NAME:type:value" lines of a "#MNU_1.0" settings file. Names point into `file`.
std::expected<std::vector<MnuValue>, std::string> ParseMnu(std::span<const std::uint8_t> file);

}  // namespace custom_render
