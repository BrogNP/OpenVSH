#pragma once

#include <filesystem>
#include <functional>

namespace platform {
class PathResolver;
}

namespace vsh {

// Where firmware from an update file is installed: dev_flash beside the program, which
// holds our own libraries too.
std::filesystem::path InstalledFirmware(const std::filesystem::path& program_folder);

// The dev_flash folder to use when none was asked for: the installed one, else the one
// that firmware.txt beside the program names. Empty if there is neither.
std::filesystem::path FindFirmware(const std::filesystem::path& program_folder);

// Unpacks a 4.93 update file to InstalledFirmware(), and takes the wave's table from
// it. Never replaces firmware that is there already. `progress`, if given, gets the
// packages done and their number. Throws std::runtime_error.
void InstallFirmware(const std::filesystem::path& pup,
                     const std::filesystem::path& program_folder,
                     const std::function<void(int, int)>& progress = {});

// Writes custom_render_plugin.wave beside our plugin, unless it is there: where the
// wave's lines start, a table inside the firmware's custom_render_plugin.sprx. A
// failure is logged, and there is then no wave.
void PrepareWave(const platform::PathResolver& resolver);

}  // namespace vsh
