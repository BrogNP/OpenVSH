#pragma once

#include "paf/export.h"

#include <filesystem>
#include <optional>
#include <string_view>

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

    // The native library that stands in for a firmware .sprx.
    std::optional<std::filesystem::path> Module(std::string_view path) const;

private:
    std::filesystem::path firmware_;
    std::filesystem::path modules_;
};

}  // namespace platform
