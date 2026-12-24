#pragma once

#include <expected>
#include <filesystem>
#include <string>

namespace platform {

// A native shared library. Unloads on destruction.
class Library {
public:
    static std::expected<Library, std::string> Open(const std::filesystem::path& path);

    Library(Library&& other) noexcept;
    Library& operator=(Library&& other) noexcept;
    ~Library();

    void* Symbol(const char* name) const;

private:
    explicit Library(void* handle) : handle_(handle) {}
    void* handle_;
};

}  // namespace platform
