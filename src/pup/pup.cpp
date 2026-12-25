#include "pup/pup.h"

#include "platform/crypto.h"

#include <zlib.h>

#include <algorithm>
#include <charconv>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <utility>

namespace pup {
namespace {

constexpr std::size_t kMaxInflated = 512u << 20;
constexpr std::size_t kTarBlock = 512;

View Slice(View data, std::uint64_t offset, std::uint64_t size) {
    if (offset > data.size() || size > data.size() - offset) {
        throw std::runtime_error("the update file is cut short");
    }
    return data.subspan(static_cast<std::size_t>(offset), static_cast<std::size_t>(size));
}

std::uint64_t Number(View data, std::uint64_t offset, int size) {
    std::uint64_t value = 0;
    for (const std::uint8_t byte : Slice(data, offset, static_cast<std::uint64_t>(size))) {
        value = value << 8 | byte;
    }
    return value;
}
std::uint32_t U32(View data, std::uint64_t offset) {
    return static_cast<std::uint32_t>(Number(data, offset, 4));
}
std::uint64_t U64(View data, std::uint64_t offset) { return Number(data, offset, 8); }

std::string Text(View data) {
    return {data.begin(), std::ranges::find(data, std::uint8_t{0})};
}

Bytes Inflate(View packed) {
    z_stream stream{};
    if (inflateInit(&stream) != Z_OK) throw std::runtime_error("cannot unpack");
    stream.next_in = const_cast<Bytef*>(packed.data());
    stream.avail_in = static_cast<uInt>(packed.size());
    Bytes out;
    int result = Z_OK;
    while (result == Z_OK) {
        const std::size_t have = out.size();
        if (have >= kMaxInflated) break;
        out.resize(std::max<std::size_t>(have * 2, std::max<std::size_t>(packed.size() * 2, 4096)));
        stream.next_out = out.data() + have;
        stream.avail_out = static_cast<uInt>(out.size() - have);
        result = inflate(&stream, Z_NO_FLUSH);
        out.resize(out.size() - stream.avail_out);
    }
    inflateEnd(&stream);
    if (result != Z_STREAM_END) throw std::runtime_error("a package does not unpack");
    return out;
}

// Where a file of the archive goes, below `target`. Nothing may end up elsewhere.
std::filesystem::path PlaceOf(const TarEntry& entry, const std::filesystem::path& target) {
    constexpr std::string_view kRoot = "dev_flash/";
    std::string_view name = entry.name;
    if (name.starts_with("./")) name.remove_prefix(2);
    if (name == "dev_flash") return target;
    const std::filesystem::path relative(
        name.starts_with(kRoot) ? name.substr(kRoot.size()) : std::string_view("/"));
    if (relative.has_root_path() || name.find_first_of("\\:") != name.npos ||
        std::ranges::find(relative, "..") != relative.end()) {
        throw std::runtime_error("unexpected file in the update: " + entry.name);
    }
    return target / relative;
}

// The encrypted container that packages and programs share.
struct Container {
    Bytes headers;  // decrypted
    std::uint32_t sections = 0;
};

std::array<std::uint8_t, 16> Sixteen(View data, std::uint64_t offset) {
    std::array<std::uint8_t, 16> out;
    std::ranges::copy(Slice(data, offset, 16), out.begin());
    return out;
}

// `kind` is 1 for a program and 3 for a package.
Container Open(View file, int kind, std::span<const Key> keys) {
    if (std::memcmp(Slice(file, 0, 4).data(), "SCE", 4) != 0 ||
        Number(file, 0x0A, 2) != static_cast<std::uint64_t>(kind)) {
        throw std::runtime_error("this is not the expected kind of encrypted file");
    }
    const std::uint64_t info_at = std::uint64_t{U32(file, 0x0C)} + 0x20;
    const std::uint64_t headers_at = info_at + 0x40;
    const std::uint64_t header_size = U64(file, 0x10);
    if (header_size < headers_at) throw std::runtime_error("an encrypted file is damaged");

    // A 16-byte key and counter, each followed by 16 zeros, which show the right key.
    Bytes info;
    const bool opened = std::ranges::any_of(keys, [&](const Key& key) {
        const View locked = Slice(file, info_at, 0x40);
        info.assign(locked.begin(), locked.end());
        platform::DecryptAes256Cbc(key.erk, key.riv, info);
        const auto zero = [](std::uint8_t byte) { return byte == 0; };
        return std::ranges::all_of(View(info).subspan(0x10, 0x10), zero) &&
               std::ranges::all_of(View(info).subspan(0x30, 0x10), zero);
    });
    if (!opened) throw std::runtime_error("no key opens this encrypted file");

    const View locked = Slice(file, headers_at, header_size - headers_at);
    Container container{Bytes(locked.begin(), locked.end())};
    platform::ApplyAes128Ctr(Sixteen(info, 0), Sixteen(info, 0x20), container.headers);
    container.sections = U32(container.headers, 0x0C);
    if (container.sections == 0 || container.sections > 64) {
        throw std::runtime_error("an encrypted file has an unexpected layout");
    }
    return container;
}

// One section, decrypted, checked and unpacked.
Bytes Section(View file, const Container& container, std::uint32_t index) {
    const View headers = container.headers;
    const std::uint64_t key_table = 0x20 + std::uint64_t{container.sections} * 0x30;
    const std::uint64_t section = 0x20 + std::uint64_t{index} * 0x30;
    const View stored = Slice(file, U64(headers, section), U64(headers, section + 8));
    Bytes data(stored.begin(), stored.end());
    if (U32(headers, section + 0x20) == 3) {
        platform::ApplyAes128Ctr(
            Sixteen(headers, key_table + std::uint64_t{U32(headers, section + 0x24)} * 16),
            Sixteen(headers, key_table + std::uint64_t{U32(headers, section + 0x28)} * 16), data);
    }
    // The hash comes with the 64-byte key it was made with.
    const std::uint64_t hash = key_table + std::uint64_t{U32(headers, section + 0x1C)} * 16;
    if (!std::ranges::equal(platform::HmacSha1(Slice(headers, hash + 0x20, 0x40), data),
                            Slice(headers, hash, 20))) {
        throw std::runtime_error("an encrypted file is damaged");
    }
    return U32(headers, section + 0x2C) == 2 ? Inflate(data) : data;
}

}  // namespace

View Find(View pup, std::uint64_t id) {
    if (pup.size() < 0x30 || std::memcmp(pup.data(), "SCEUF\0\0", 8) != 0) {
        throw std::runtime_error("this is not a PS3 update file");
    }
    const std::uint64_t count = U64(pup, 0x18);
    if (count > 64) throw std::runtime_error("the update file is damaged");
    for (std::uint64_t i = 0; i < count; ++i) {
        const std::uint64_t entry = 0x30 + i * 0x20;
        if (U64(pup, entry) == id) return Slice(pup, U64(pup, entry + 8), U64(pup, entry + 16));
    }
    return {};
}

void ReadTar(View tar, const std::function<void(const TarEntry&)>& entry) {
    for (std::uint64_t at = 0; at + kTarBlock <= tar.size();) {
        const View header = Slice(tar, at, kTarBlock);
        if (header[0] == 0) return;
        if (std::memcmp(&header[257], "ustar", 5) != 0) {
            throw std::runtime_error("an archive in the update is damaged");
        }
        const std::string octal = Text(header.subspan(124, 12));
        const std::size_t first = std::min(octal.find_first_not_of(' '), octal.size());
        std::uint64_t size = 0;
        const auto [end, error] =
            std::from_chars(octal.data() + first, octal.data() + octal.size(), size, 8);
        if (error != std::errc{}) throw std::runtime_error("an archive in the update is damaged");
        TarEntry found{Text(header.first(100)), header[156] == '5', {}};
        // GNU's variant keeps something else where the prefix would be.
        if (const std::string prefix = Text(header.subspan(345, 155));
            header[262] == 0 && !prefix.empty()) {
            found.name = prefix + "/" + found.name;
        }
        while (found.name.ends_with('/')) found.name.pop_back();
        found.data = Slice(tar, at + kTarBlock, size);
        // Only files and folders. Others, such as links, do not occur.
        if (!found.folder && header[156] != '0' && header[156] != 0) {
            throw std::runtime_error("unexpected entry in the update: " + found.name);
        }
        entry(found);
        at += kTarBlock + (size + kTarBlock - 1) / kTarBlock * kTarBlock;
    }
}

Bytes OpenPackage(View package, std::span<const Key> keys) {
    const Container container = Open(package, 3, keys);
    // The first two describe the package and the third is what it carries.
    if (container.sections < 3) throw std::runtime_error("unexpected package layout");
    return Section(package, container, 2);
}

Bytes ReadModule(View self, std::uint64_t address, std::uint64_t size, std::span<const Key> keys) {
    const Container container = Open(self, 1, keys);
    // The program headers are those of the ELF inside, and are not encrypted.
    const std::uint64_t programs = U64(self, 0x38);
    for (std::uint32_t i = 0; i < container.sections; ++i) {
        const std::uint64_t section = 0x20 + std::uint64_t{i} * 0x30;
        if (U32(container.headers, section + 0x10) != 2) continue;  // not a segment
        const std::uint64_t program =
            programs + std::uint64_t{U32(container.headers, section + 0x14)} * 56;
        const std::uint64_t start = U64(self, program + 16);
        if (U32(self, program) != 1 || address < start) continue;  // PT_LOAD
        if (address - start > U64(self, program + 32)) continue;
        const Bytes segment = Section(self, container, i);
        const View found = Slice(segment, address - start, size);
        return {found.begin(), found.end()};
    }
    throw std::runtime_error("nothing is loaded at that address");
}

void ExtractDevFlash(View pup, std::span<const Key> keys, const std::filesystem::path& target,
                     const std::function<void(int, int)>& progress,
                     const std::function<void(const TarEntry&)>& program) {
    namespace fs = std::filesystem;
    std::vector<View> packages;
    ReadTar(Find(pup, kUpdateFiles), [&](const TarEntry& entry) {
        if (!entry.folder && entry.name.starts_with("dev_flash_")) packages.push_back(entry.data);
    });
    if (packages.empty()) throw std::runtime_error("the update has no dev_flash in it");
    const fs::path version = fs::path("vsh") / "etc" / "version.txt";
    if (fs::exists(target / version)) {
        throw std::runtime_error("there is firmware in " + target.string() + " already");
    }

    fs::path partial = target;
    partial += ".partial";
    fs::remove_all(partial);  // left by a run that was stopped
    try {
        const int count = static_cast<int>(packages.size());
        progress(0, count);
        for (int i = 0; i < count; ++i) {
            const Bytes tar = OpenPackage(packages[static_cast<std::size_t>(i)], keys);
            ReadTar(tar, [&](const TarEntry& entry) {
                const fs::path place = PlaceOf(entry, partial);
                if (entry.folder) {
                    fs::create_directories(place);
                    return;
                }
                if (entry.name.ends_with(".self") || entry.name.ends_with(".sprx")) {
                    program(entry);
                    return;
                }
                fs::create_directories(place.parent_path());
                std::ofstream file(place, std::ios::binary);
                file.write(reinterpret_cast<const char*>(entry.data.data()),
                           static_cast<std::streamsize>(entry.data.size()));
                file.close();
                if (!file) throw std::runtime_error("cannot write " + place.string());
            });
            progress(i + 1, count);
        }
        std::vector<fs::path> files;
        for (const auto& found : fs::recursive_directory_iterator(partial)) {
            const fs::path relative = found.path().lexically_relative(partial);
            if (found.is_directory()) {
                fs::create_directories(target / relative);
            } else if (relative != version) {
                files.push_back(relative);
            }
        }
        if (fs::exists(partial / version)) files.push_back(version);
        for (const fs::path& file : files) {
            fs::create_directories((target / file).parent_path());
            fs::rename(partial / file, target / file);
        }
        fs::remove_all(partial);
    } catch (...) {
        std::error_code ignored;
        fs::remove_all(partial, ignored);
        throw;
    }
}

}  // namespace pup
