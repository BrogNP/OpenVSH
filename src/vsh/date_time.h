#pragma once

#include "paf/export.h"
#include "paf/text.h"

#include <cstdint>
#include <ctime>
#include <string>

namespace vsh {

// The date and time as the status strip shows them. `date_format` is 1 for the day
// before the month, and `time_format` 0 for a 12-hour clock. vsh.elf: 0x33F8EC and
// paf::DateTime::Format 0x425D20.
PAF_API std::u16string FormatDateTime(const std::tm& time, std::uint32_t date_format,
                                      std::uint32_t time_format);

// Shows the clock in a text and keeps it right. vsh.elf: 0x33FB58.
PAF_API void ShowDateTime(paf::PhText& text);

}  // namespace vsh
