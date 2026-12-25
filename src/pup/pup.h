#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Reads the console's update files, PS3UPDAT.PUP. All of these throw
// std::runtime_error when the file is damaged.
namespace pup {

using Bytes = std::vector<std::uint8_t>;
using View = std::span<const std::uint8_t>;

// What opens a package or a program. The ones used are in keys.h.
struct Key {
    std::array<std::uint8_t, 32> erk;
    std::array<std::uint8_t, 16> riv;
};
// One of the files in the container. Empty if there is none.
inline constexpr std::uint64_t kVersion = 0x100;  // text, such as "4.93"
inline constexpr std::uint64_t kUpdateFiles = 0x300;  // a tar with the packages
View Find(View pup, std::uint64_t id);

struct TarEntry {
    std::string name;
    bool folder = false;
    View data;
};
void ReadTar(View tar, const std::function<void(const TarEntry&)>& entry);

// Decrypts, checks and unpacks the contents of a package, which are a tar.
Bytes OpenPackage(View package, std::span<const Key> keys);

// The `size` bytes that a program (.self or .sprx) loads at `address`.
Bytes ReadModule(View self, std::uint64_t address, std::uint64_t size, std::span<const Key> keys);

// Writes the update's dev_flash into `target`, which may hold other files already but
// no installed firmware. vsh/etc/version.txt is put there last, so it shows that the
// rest is complete. The console's programs (.self and .sprx) are not written, only
// passed to `program`. `progress` gets the packages done and their number.
void ExtractDevFlash(View pup, std::span<const Key> keys, const std::filesystem::path& target,
                     const std::function<void(int, int)>& progress,
                     const std::function<void(const TarEntry&)>& program);

}  // namespace pup
