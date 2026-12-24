#pragma once

#include "paf/export.h"

#include <format>
#include <string_view>

namespace paf {

PAF_API void LogLine(std::string_view line);

template <class... Args>
void Log(std::format_string<Args...> format, Args&&... args) {
    LogLine(std::format(format, std::forward<Args>(args)...));
}

}  // namespace paf
