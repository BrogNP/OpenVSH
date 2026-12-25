#include "vsh/firmware.h"

#include "paf/log.h"
#include "platform/path_resolver.h"
#include "pup/keys.h"

#include <format>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace vsh {
namespace {

constexpr const char* kWavePlugin = "custom_render_plugin.sprx";
constexpr std::uint64_t kWaveAddress = 0x97C18, kWaveSize = 8664;  // 361 positions and velocities

// Takes the table out of the firmware's plugin and writes it to `target`.
void WriteWave(pup::View self, const std::filesystem::path& target) {
    const auto table = pup::ReadModule(self, kWaveAddress, kWaveSize, pup::kModuleKeys);
    std::filesystem::create_directories(target.parent_path());
    std::ofstream file(target, std::ios::binary);
    file.write(reinterpret_cast<const char*>(table.data()),
               static_cast<std::streamsize>(table.size()));
    file.close();
    if (!file) throw std::runtime_error("cannot write " + target.string());
}

}  // namespace

std::filesystem::path InstalledFirmware(const std::filesystem::path& program_folder) {
    return (program_folder / "dev_flash").make_preferred();
}

std::filesystem::path FindFirmware(const std::filesystem::path& program_folder) {
    std::error_code error;
    const auto installed = InstalledFirmware(program_folder);
    if (std::filesystem::exists(installed / "vsh/etc/version.txt", error)) return installed;
    // UTF-8, written by CMake from OPENVSH_FIRMWARE_DIR.
    std::ifstream file(program_folder / "firmware.txt");
    std::string line;
    std::getline(file, line);
    return std::u8string(line.begin(), line.end());
}

void InstallFirmware(const std::filesystem::path& path,
                     const std::filesystem::path& program_folder,
                     const std::function<void(int, int)>& progress) {
    const auto target = InstalledFirmware(program_folder);
    if (std::filesystem::exists(target / "vsh/etc/version.txt")) {
        throw std::runtime_error(std::format("There is firmware in {} already.", target.string()));
    }
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("cannot open " + path.string());
    pup::Bytes update(std::filesystem::file_size(path));
    file.read(reinterpret_cast<char*>(update.data()), static_cast<std::streamsize>(update.size()));
    if (!file) throw std::runtime_error("cannot read " + path.string());

    // Every address and constant in this project comes from 4.93.
    const auto version = pup::Find(update, pup::kVersion);
    const std::string text(version.begin(), version.end());
    if (!text.starts_with("4.93")) {
        throw std::runtime_error(std::format("firmware 4.93 is required, this update is {}",
                                             text.substr(0, text.find_first_of("\r\n"))));
    }
    paf::Log("firmware: installing 4.93 to {}", target.string());
    pup::Bytes wave_plugin;
    pup::ExtractDevFlash(
        update, pup::kPackageKeys, target,
        [&](int done, int count) {
            if (progress) progress(done, count);
            if (done % 5 == 0 || done == count) {
                paf::Log("firmware: {} of {} packages", done, count);
            }
        },
        [&](const pup::TarEntry& entry) {
            if (entry.name.ends_with(kWavePlugin)) {
                wave_plugin.assign(entry.data.begin(), entry.data.end());
            }
        });
    try {
        WriteWave(wave_plugin, target / "vsh/module/custom_render_plugin.wave");
    } catch (const std::exception& error) {
        paf::Log("firmware: no wave: {}", error.what());
    }
}

void PrepareWave(const platform::PathResolver& resolver) {
    constexpr const char* kPlugin = "/dev_flash/vsh/module/custom_render_plugin.sprx";
    try {
        const auto module = resolver.Module(kPlugin);
        if (!module) return;
        const auto target = module->parent_path() / "custom_render_plugin.wave";
        std::error_code error;
        if (std::filesystem::file_size(target, error) == kWaveSize) return;
        const auto self = resolver.Read(kPlugin);
        if (!self) throw std::runtime_error(self.error());
        WriteWave(*self, target);
    } catch (const std::exception& error) {
        paf::Log("firmware: no wave: {}", error.what());
    }
}

}  // namespace vsh
