#pragma once

#include <filesystem>
#include <functional>

namespace platform {

// Gets the packages done and their number.
using SetupProgress = std::function<void(int, int)>;

// Runs on another thread. Throws std::runtime_error.
using FirmwareInstall = std::function<void(const std::filesystem::path& update,
                                           const SetupProgress& progress)>;

// The window of the first start, which takes a PS3UPDAT.PUP from a file dialog or a
// drop. True once it is installed, false if the window was closed instead.
// Throws std::runtime_error if the window cannot be created.
bool RunFirmwareSetup(const FirmwareInstall& install);

}  // namespace platform
