#include "platform/local_time.h"

namespace platform {
namespace {

std::time_t g_offset = 0;

}  // namespace

std::tm LocalTime() {
    const std::time_t now = std::time(nullptr) + g_offset;
    std::tm local{};
#if defined(_WIN32)
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    return local;
}

void SetLocalTime(std::tm start) {
    start.tm_isdst = -1;
    g_offset = std::mktime(&start) - std::time(nullptr);
}

}  // namespace platform
