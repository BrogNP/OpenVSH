#include "platform/path_resolver.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <string>

namespace platform {
namespace {

// The part after `prefix`, or nothing if it could leave that folder.
std::optional<std::filesystem::path> FlashRelative(std::string_view path,
                                                   std::string_view prefix = "/dev_flash/") {
    if (!path.starts_with(prefix)) return std::nullopt;
    path.remove_prefix(prefix.size());
    if (path.empty() || path.find_first_of("\\:") != path.npos) return std::nullopt;
    const std::filesystem::path relative(path);
    if (relative.has_root_path() || std::ranges::find(relative, "..") != relative.end()) {
        return std::nullopt;
    }
    return relative;
}

}  // namespace

PathResolver::PathResolver(std::filesystem::path firmware, std::filesystem::path modules)
    : firmware_(std::move(firmware)), modules_(std::move(modules)) {}

std::optional<std::filesystem::path> PathResolver::Resource(std::string_view path) const {
    const auto relative = FlashRelative(path);
    if (!relative) return std::nullopt;
    return firmware_ / *relative;
}

std::optional<std::filesystem::path> PathResolver::Writable(std::string_view path) const {
    for (const char* const device : {"dev_flash2", "dev_hdd0"}) {
        if (const auto relative = FlashRelative(path, std::string("/") + device + "/")) {
            return modules_ / device / *relative;
        }
    }
    return std::nullopt;
}

std::expected<std::vector<std::uint8_t>, std::string> PathResolver::Read(
    std::string_view path) const {
    const auto native = Resource(path);
    if (!native) return std::unexpected("not a firmware path");
    std::ifstream file(*native, std::ios::binary);
    if (!file) return std::unexpected("cannot open " + native->string());
    return std::vector<std::uint8_t>{std::istreambuf_iterator<char>(file), {}};
}

namespace {
const PathResolver* g_current = nullptr;
}

const PathResolver* PathResolver::Current() { return g_current; }
void PathResolver::SetCurrent(const PathResolver* resolver) { g_current = resolver; }

std::optional<std::filesystem::path> PathResolver::Module(std::string_view path) const {
    auto relative = FlashRelative(path);
    if (!relative || relative->extension() != ".sprx") return std::nullopt;
#if defined(_WIN32)
    relative->replace_extension(".dll");
#else
    relative->replace_extension(".so");
#endif
    return modules_ / "dev_flash" / *relative;
}

}  // namespace platform
