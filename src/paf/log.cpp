#include "paf/log.h"

#include <cstdio>
#include <mutex>

namespace paf {

void LogLine(std::string_view line) {
    static std::mutex mutex;
    const std::lock_guard lock(mutex);
    std::fprintf(stderr, "%.*s\n", static_cast<int>(line.size()), line.data());
}

}  // namespace paf
