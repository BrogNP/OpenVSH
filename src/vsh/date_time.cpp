#include "vsh/date_time.h"

#include "platform/local_time.h"
#include "xsetting/settings.h"

#include <format>

namespace vsh {
namespace {

constexpr int kTimer = 0x64;
constexpr float kUpdateMs = 1000.0f;  // 0x68C260

// For a setting that cannot be read.
constexpr std::uint32_t kDateFormat = 0, kTimeFormat = 1;

}  // namespace

// Only minutes get a leading zero.
std::u16string FormatDateTime(const std::tm& time, std::uint32_t date_format,
                              std::uint32_t time_format) {
    const int day = time.tm_mday, month = time.tm_mon + 1;
    std::string text = date_format == 1 ? std::format("{}/{}", day, month)
                                        : std::format("{}/{}", month, day);
    if (time_format == 0) {
        const int hour = time.tm_hour % 12;
        text += std::format(" {}:{:02} {}", hour == 0 ? 12 : hour, time.tm_min,
                            time.tm_hour < 12 ? "AM" : "PM");
    } else {
        text += std::format(" {}:{:02}", time.tm_hour, time.tm_min);
    }
    return {text.begin(), text.end()};
}

void ShowDateTime(paf::PhText& text) {
    using xsetting::Id;
    const auto* const settings = xsetting::Settings::Current();
    const auto read = [&](Id id, std::uint32_t otherwise) {
        return settings ? settings->GetInt(id).value_or(otherwise) : otherwise;
    };
    text.SetText(FormatDateTime(platform::LocalTime(), read(Id::DateFormat, kDateFormat),
                                read(Id::TimeFormat, kTimeFormat)));
    text.SetTimer(kTimer, kUpdateMs, [&text] { ShowDateTime(text); });
}

}  // namespace vsh
