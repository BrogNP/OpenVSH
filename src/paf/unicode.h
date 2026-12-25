#pragma once

#include "paf/export.h"

#include <optional>
#include <string>
#include <string_view>

namespace paf {

// Nothing if the text is not UTF-8.
PAF_API std::optional<std::u16string> Utf16(std::string_view utf8);
// Halves without their other half become question marks.
PAF_API std::string Utf8(std::u16string_view utf16);

}  // namespace paf
