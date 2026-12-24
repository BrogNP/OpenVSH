#include "platform/library.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <system_error>
#include <utility>

namespace platform {

std::expected<Library, std::string> Library::Open(const std::filesystem::path& path) {
    const HMODULE handle = LoadLibraryW(std::filesystem::absolute(path).c_str());
    if (!handle) {
        return std::unexpected(
            std::system_category().message(static_cast<int>(GetLastError())));
    }
    return Library(handle);
}

Library::Library(Library&& other) noexcept : handle_(std::exchange(other.handle_, nullptr)) {}

Library& Library::operator=(Library&& other) noexcept {
    std::swap(handle_, other.handle_);
    return *this;
}

Library::~Library() {
    if (handle_) FreeLibrary(static_cast<HMODULE>(handle_));
}

void* Library::Symbol(const char* name) const {
    return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(handle_), name));
}

}  // namespace platform
