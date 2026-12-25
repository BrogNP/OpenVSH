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

std::string Clock(const std::tm& time, std::uint32_t time_format) {
    if (time_format != 0) return std::format(" {}:{:02}", time.tm_hour, time.tm_min);
    const int hour = time.tm_hour % 12;
    return std::format(" {}:{:02} {}", hour == 0 ? 12 : hour, time.tm_min,
                       time.tm_hour < 12 ? "AM" : "PM");
}

std::uint32_t Read(xsetting::Id id, std::uint32_t otherwise) {
    const auto* const settings = xsetting::Settings::Current();
    return settings ? settings->GetInt(id).value_or(otherwise) : otherwise;
}

}  // namespace

// Only minutes get a leading zero.
std::u16string FormatDateTime(const std::tm& time, std::uint32_t date_format,
                              std::uint32_t time_format) {
    const int day = time.tm_mday, month = time.tm_mon + 1;
    std::string text = date_format == 1 ? std::format("{}/{}", day, month)
                                        : std::format("{}/{}", month, day);
    text += Clock(time, time_format);
    return {text.begin(), text.end()};
}

std::u16string FormatFullDateTime(const std::tm& time, std::uint32_t date_format,
                                  std::uint32_t time_format) {
    const int day = time.tm_mday, month = time.tm_mon + 1, year = time.tm_year + 1900;
    const std::string text = (date_format == 0   ? std::format("{}/{}/{}", year, month, day)
                              : date_format == 1 ? std::format("{}/{}/{}", day, month, year)
                                                 : std::format("{}/{}/{}", month, day, year)) +
                             Clock(time, time_format);
    return {text.begin(), text.end()};
}

std::u16string FormatMoment(std::int64_t seconds) {
    using xsetting::Id;
    const std::time_t moment = seconds;
    std::tm time{};
#ifdef _WIN32
    localtime_s(&time, &moment);
#else
    localtime_r(&moment, &time);
#endif
    return FormatFullDateTime(time, Read(Id::DateFormat, kDateFormat),
                              Read(Id::TimeFormat, kTimeFormat));
}

void ShowDateTime(paf::PhText& text) {
    using xsetting::Id;
    text.SetText(FormatDateTime(platform::LocalTime(), Read(Id::DateFormat, kDateFormat),
                                Read(Id::TimeFormat, kTimeFormat)));
    text.SetTimer(kTimer, kUpdateMs, [&text] { ShowDateTime(text); });
}

}  // namespace vsh
