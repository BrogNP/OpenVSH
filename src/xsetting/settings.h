#pragma once

#include "paf/export.h"
#include "xmw/registry.h"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <string>
#include <string_view>

namespace xsetting {

// Settings that the shell uses, by the numbers in the table at 0x6CA3D0.
enum class Id : std::uint16_t {
    Nickname = 0x68,
    Language = 0x69,
    ButtonAssign = 0x72,
    SoundEffect = 0x77,
    DateFormat = 0x9A,
    TimeFormat = 0x9B,
    AudioMultiOutput = 0xBB,
    DlnaFlag = 0x1A9,
    CategoryVersion = 0x1C5,
};

// The settings, kept in xRegistry.sys. vsh.elf: xsetting, whose reads and writes
// go through 0x47D5C4 and 0x47DB18. docs/research/registry.md.
class PAF_API Settings {
public:
    // Reads the registry in `etc`, the folder that stands for /dev_flash2/etc, or
    // its backup. Without either, makes one with the console's defaults.
    explicit Settings(std::filesystem::path etc);

    // Set once at startup; it must outlive the plugins.
    static Settings* Current();
    static void SetCurrent(Settings* settings);

    std::expected<std::uint32_t, std::string> GetInt(Id id) const;
    std::expected<std::string, std::string> GetString(Id id) const;
    // Changes a setting and writes the file. False if either fails.
    bool SetInt(Id id, std::uint32_t value);

    // xSettingSystemInfoGetInterface. Each has a fallback for a setting that
    // cannot be read, as on the console.
    bool CrossDecides() const;               // +0x10, used at 0xD3DDC
    bool SoundEffect() const;                // +0x64
    bool SetSoundEffect(bool on);            // +0x60

    // For what the table does not have, such as each user's settings. Call Save after
    // changing it.
    const xmw::Registry& registry() const { return registry_; }
    xmw::Registry& registry() { return registry_; }
    bool Save() const;

private:
    bool Load(const std::filesystem::path& file);
    void Create();
    void AddMissing();

    std::filesystem::path etc_;
    xmw::Registry registry_;
};

// The path of a setting, or null.
PAF_API const char* PathOf(Id id);

}  // namespace xsetting
