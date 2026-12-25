#pragma once

#include "paf/export.h"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace platform {

// Maps firmware paths to files on this machine. Shell code only ever uses
// firmware paths, such as /dev_flash/vsh/module/xmb_plugin.sprx.
class PAF_API PathResolver {
public:
    // `firmware` is the user's dev_flash folder and is never written to.
    // `modules` is the folder that contains our own dev_flash tree of libraries.
    PathResolver(std::filesystem::path firmware, std::filesystem::path modules);

    // A read-only firmware file. Empty if the path is not under /dev_flash.
    std::optional<std::filesystem::path> Resource(std::string_view path) const;

    // The whole of a firmware file, or why it could not be read.
    std::expected<std::vector<std::uint8_t>, std::string> Read(std::string_view path) const;

    // The resolver plugins use, or null. Set once at startup; it must outlive them.
    static const PathResolver* Current();
    static void SetCurrent(const PathResolver* resolver);

    // A file under /dev_flash2, where the console keeps its settings, or /dev_hdd0.
    // These are folders of our own beside the libraries, not the user's firmware.
    std::optional<std::filesystem::path> Writable(std::string_view path) const;

    // The native library that stands in for a firmware .sprx.
    std::optional<std::filesystem::path> Module(std::string_view path) const;

private:
    std::filesystem::path firmware_;
    std::filesystem::path modules_;
};

}  // namespace platform
