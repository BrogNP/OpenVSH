#include "xsetting/settings.h"

#include "paf/log.h"

#include <array>
#include <chrono>
#include <format>
#include <fstream>
#include <iterator>
#include <span>
#include <system_error>
#include <vector>

namespace xsetting {
namespace {

struct Setting {
    std::uint16_t id;
    const char* path;
    bool reset;             // returns to its default with the others
    int region;             // a row of kRegions that replaces the default, or -1
    std::uint32_t number;
    const char* text;       // null for a number
};

constexpr std::size_t kRegionCount = 15;
struct RegionRow {
    std::array<std::uint32_t, kRegionCount> numbers;
    std::array<const char*, kRegionCount> texts;
};

enum class Kind { Int, String, Folder };
struct Key {
    const char* path;
    Kind kind;
    std::uint32_t number;
    const char* text;
};

#include "xsetting/setting_table.inc"

// A console reads its region from its hardware. When that fails it takes 0x84, the
// American one, whose column is 1. 0x47FA64 and 0x47D358.
constexpr std::size_t kRegion = 1;

constexpr std::uint32_t kVersion = 0x45004;  // of the settings in 4.93. 0x47FA64.
// Takes a value from the activation of ATRAC, or 0 without one. 0x47F118.
constexpr std::uint16_t kAtracCodec = 0x35;

constexpr const char* kFile = "xRegistry.sys";
constexpr const char* kDamagedFile = "xRegistry.sys.val";
constexpr const char* kBackupFolder = "backup";

const Setting* Find(Id id) {
    for (const Setting& setting : kSettings) {
        if (setting.id == static_cast<std::uint16_t>(id)) return &setting;
    }
    return nullptr;
}

std::uint32_t Number(const Setting& setting) {
    return setting.region < 0 ? setting.number : kRegions[setting.region].numbers[kRegion];
}
const char* Text(const Setting& setting) {
    return setting.region < 0 ? setting.text : kRegions[setting.region].texts[kRegion];
}

std::string Name(const std::filesystem::path& path) {
    const auto name = path.u8string();
    return {name.begin(), name.end()};
}

// Writes beside the file first, so that a crash cannot damage it.
bool WriteFile(const std::filesystem::path& path, std::span<const std::uint8_t> bytes) {
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    std::filesystem::path temporary = path;
    temporary += ".tmp";
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
    file.close();
    if (file) std::filesystem::rename(temporary, path, error);
    if (file && !error) return true;
    paf::Log("xsetting: cannot write {}", Name(path));
    return false;
}

Settings* g_current = nullptr;

}  // namespace

const char* PathOf(Id id) {
    const Setting* const setting = Find(id);
    return setting ? setting->path : nullptr;
}

Settings* Settings::Current() { return g_current; }
void Settings::SetCurrent(Settings* settings) { g_current = settings; }

// 0x52BDAC and 0x47FA64.
Settings::Settings(std::filesystem::path etc) : etc_(std::move(etc)) {
    const auto file = etc_ / kFile, backup = etc_ / kBackupFolder / kFile;
    std::error_code error;
    if (!Load(file)) {
        // Keep what cannot be read. 0x5374AC.
        if (std::filesystem::exists(file, error)) {
            std::filesystem::rename(file, etc_ / kDamagedFile, error);
            if (error) paf::Log("xsetting: cannot keep the damaged {}", Name(file));
        }
        if (Load(backup)) {
            paf::Log("xsetting: restored the settings from {}", Name(backup));
        } else {
            Create();
        }
        Save();
        return;
    }
    const auto version = GetInt(Id::CategoryVersion);
    if (version && *version >= kVersion) return;
    // The console also converts what older firmware wrote, which has not been traced.
    AddMissing();
    Save();
}

bool Settings::Load(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return false;
    const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
    auto registry = xmw::Registry::Parse(bytes);
    if (!registry) {
        paf::Log("xsetting: {}: {}", Name(path), registry.error());
        return false;
    }
    registry_ = std::move(*registry);
    return true;
}

void Settings::Create() {
    registry_ = {};
    // 0x52D088.
    for (const Key& key : kFirstKeys) {
        switch (key.kind) {
            case Kind::Int: registry_.AddInt(key.path, key.number); break;
            case Kind::String: registry_.AddString(key.path, key.text ? key.text : ""); break;
            case Kind::Folder: registry_.AddFolder(key.path); break;
        }
    }
    registry_.FinishNew();
    AddMissing();
    // 0x47F268.
    for (const Setting& setting : kSettings) {
        if (!setting.reset) continue;
        if (setting.text) {
            registry_.SetString(setting.path, Text(setting));
        } else {
            registry_.SetInt(setting.path, Number(setting));
        }
    }
    const auto now = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now().time_since_epoch());
    registry_.SetString(PathOf(Id::Nickname), std::format("PS3-{:03}", now.count() % 1000));
    registry_.SetInt(PathOf(Id::CategoryVersion), kVersion);
}

// 0x47EFFC.
void Settings::AddMissing() {
    for (const Setting& setting : kSettings) {
        const std::string_view path = setting.path;
        if (registry_.Has(path)) continue;
        for (auto end = path.find('/', 1); end != path.npos; end = path.find('/', end + 1)) {
            registry_.AddFolder(path.substr(0, end));
        }
        const bool added = setting.text ? registry_.AddString(path, Text(setting))
                                        : registry_.AddInt(path, setting.id == kAtracCodec
                                                                     ? 0
                                                                     : Number(setting));
        if (!added) paf::Log("xsetting: cannot add {}", path);
    }
}

bool Settings::Save() const {
    const auto bytes = registry_.Serialize();
    const bool saved = WriteFile(etc_ / kFile, bytes);
    return WriteFile(etc_ / kBackupFolder / kFile, bytes) && saved;
}

std::expected<std::uint32_t, std::string> Settings::GetInt(Id id) const {
    const char* const path = PathOf(id);
    if (!path) return std::unexpected("no such setting");
    return registry_.GetInt(path);
}

std::expected<std::string, std::string> Settings::GetString(Id id) const {
    const char* const path = PathOf(id);
    if (!path) return std::unexpected("no such setting");
    return registry_.GetString(path);
}

bool Settings::SetInt(Id id, std::uint32_t value) {
    const char* const path = PathOf(id);
    return path && registry_.SetInt(path, value) && Save();
}

bool Settings::CrossDecides() const { return GetInt(Id::ButtonAssign).value_or(1) != 0; }
bool Settings::SoundEffect() const { return GetInt(Id::SoundEffect).value_or(1) != 0; }
bool Settings::SetSoundEffect(bool on) { return SetInt(Id::SoundEffect, on); }

}  // namespace xsetting
