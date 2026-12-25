#include "xmw/registry.h"

#include <algorithm>
#include <array>
#include <format>
#include <map>
#include <utility>

namespace xmw {
namespace {

// 0x69E408, and an older form that has no checksums.
constexpr std::array<std::uint8_t, 16> kHeader = {0xBC, 0xAD, 0xAD, 0xBC, 0, 0, 0, 0x90,
                                                  0,    0,    0,    2,    0xBC, 0xAD, 0xAD, 0xBC};
constexpr std::array<std::uint8_t, 16> kOldHeader = {0xBC, 0xAD, 0xAD, 0xBC, 0, 0, 0, 0x80,
                                                     0,    0,    0,    1,    0xBC, 0xAD, 0xAD, 0xBC};
constexpr std::array<std::uint8_t, 5> kEnd = {0xAA, 0xBB, 0xCC, 0xDD, 0xEE};
constexpr std::size_t kEndSize = 7;  // with half of a position. 0x702298.

constexpr std::size_t kKeys = 0x10, kCounts = 0xFFF0, kValues = 0x10000, kFileSize = 0x40000;
constexpr std::size_t kMaxFileSize = 0x300000;
// Past this the console continues at 0x80000, which we do not support. 0x534380.
constexpr std::size_t kKeysLimit = 0xFFA0;
constexpr std::size_t kMaxPath = 0x3FF, kMaxValue = 0x7FFF;
constexpr std::size_t kKeyExtra = 6, kValueExtra = 10;  // bytes around the contents
constexpr std::uint8_t kDeleted = 0xFA;

// CRC-16/CCITT from 0x10FA. 0x537314.
std::uint16_t Checksum(std::span<const std::uint8_t> bytes) {
    std::uint32_t crc = 0x10FA;
    for (const std::uint8_t byte : bytes) {
        crc ^= static_cast<std::uint32_t>(byte) << 8;
        for (int i = 0; i < 8; ++i) crc = (crc & 0x8000 ? crc << 1 ^ 0x1021 : crc << 1) & 0xFFFF;
    }
    return static_cast<std::uint16_t>(crc);
}

std::uint32_t Read16(const std::uint8_t* at) { return at[0] << 8 | at[1]; }
std::uint32_t Read32(const std::uint8_t* at) { return Read16(at) << 16 | Read16(at + 2); }
void Write16(std::uint8_t* at, std::size_t value) {
    at[0] = static_cast<std::uint8_t>(value >> 8);
    at[1] = static_cast<std::uint8_t>(value);
}
void Write32(std::uint8_t* at, std::size_t value) {
    Write16(at, value >> 16);
    Write16(at + 2, value);
}

// 0x53746C. `size` is what comes before the mark.
void WriteEnd(std::uint8_t* at, std::size_t size) {
    std::ranges::copy(kEnd, at);
    Write16(at + kEnd.size(), (size + kEndSize) >> 16);
}

std::array<std::uint8_t, 4> Bytes(std::uint32_t value) {
    std::array<std::uint8_t, 4> bytes;
    Write32(bytes.data(), value);
    return bytes;
}

std::span<const std::uint8_t> Bytes(std::string_view text) {
    return {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()};
}

}  // namespace

// 0x534EE0 for the keys and 0x5349FC for the values.
std::expected<Registry, std::string> Registry::Parse(std::span<const std::uint8_t> file) {
    if (file.size() < kFileSize - 1) return std::unexpected("the file is too short");
    file = file.first(std::min(file.size(), kMaxFileSize));
    const bool old = std::ranges::equal(file.first(16), kOldHeader);
    if (!old && !std::ranges::equal(file.first(16), kHeader)) {
        return std::unexpected("the header is wrong");
    }
    const auto ends = [&](std::size_t at, std::size_t limit) {
        return at + kEnd.size() <= limit && std::ranges::equal(file.subspan(at, kEnd.size()), kEnd);
    };

    Registry registry;
    std::map<std::size_t, std::size_t> by_offset;
    std::size_t at = kKeys;
    while (!ends(at, kCounts)) {
        if (at + kKeyExtra > kCounts) return std::unexpected("the keys have no end");
        const std::size_t length = Read16(&file[at + 2]);
        if (length > kMaxPath || at + kKeyExtra + length > kCounts) {
            return std::unexpected(std::format("bad key at {:#x}", at));
        }
        const auto path = file.subspan(at + 5, length);
        if (!old && Checksum(path) != Read16(&file[at])) {
            return std::unexpected(std::format("bad checksum at {:#x}", at));
        }
        by_offset[at - kKeys] = registry.keys_.size();
        registry.keys_.push_back({std::string(path.begin(), path.end()), file[at + 4]});
        at += length + kKeyExtra;
    }
    registry.key_bytes_ = at - kKeys;
    registry.key_count_ = static_cast<std::uint16_t>(Read16(&file[kCounts + 2]));
    registry.value_count_ = static_cast<std::uint16_t>(Read16(&file[kCounts + 6]));

    at = kValues;
    std::vector<std::uint8_t> record;
    while (!ends(at, file.size())) {
        if (at + kValueExtra > file.size()) return std::unexpected("the values have no end");
        const std::size_t length = Read16(&file[at + 6]);
        if (at + kValueExtra + length > file.size()) {
            return std::unexpected(std::format("bad value at {:#x}", at));
        }
        const auto stored = file.subspan(at, length + kValueExtra);
        record.assign(stored.begin(), stored.end());
        Write16(&record[4], 0);
        if (!old && Checksum(record) != Read16(&file[at + 4])) {
            return std::unexpected(std::format("bad checksum at {:#x}", at));
        }
        const auto key = by_offset.find(Read32(&file[at]));
        if (file[at + 8] != kDeleted && key != by_offset.end()) {
            Value value{key->second, static_cast<Type>(file[at + 8]),
                        {record.begin() + 9, record.end() - 1}};
            if (Value* const before = registry.FindValue(key->second)) {
                registry.value_bytes_ -= before->data.size() + kValueExtra;
                *before = std::move(value);
            } else {
                registry.values_.push_back(std::move(value));
            }
            registry.value_bytes_ += length + kValueExtra;
        }
        at += length + kValueExtra;
    }
    // A key that lost its value gets a blank one. 0x5352F8.
    for (std::size_t i = 0; i < registry.keys_.size(); ++i) {
        const auto type = static_cast<Type>(registry.keys_[i].kind);
        if ((type != Type::Int && type != Type::String) || registry.FindValue(i)) continue;
        const std::string path = registry.keys_[i].path;
        registry.Set(path, type, std::vector<std::uint8_t>(type == Type::Int ? 4 : 0xFF));
    }
    return registry;
}

std::vector<std::uint8_t> Registry::Serialize() const {
    std::vector<std::uint8_t> file(kFileSize);
    std::ranges::copy(kHeader, file.begin());
    std::vector<std::size_t> offsets;
    std::size_t at = kKeys;
    for (const Key& key : keys_) {
        offsets.push_back(at - kKeys);
        Write16(&file[at], Checksum(Bytes(key.path)));
        Write16(&file[at + 2], key.path.size());
        file[at + 4] = key.kind;
        std::ranges::copy(Bytes(key.path), file.begin() + static_cast<std::ptrdiff_t>(at + 5));
        at += key.path.size() + kKeyExtra;
    }
    WriteEnd(&file[at], at - kKeys);

    // 0x531C74. The checksum covers the unused half of each count.
    const std::size_t blank = Checksum(std::array<std::uint8_t, 2>{});
    Write32(&file[kCounts], blank << 16 | key_count_);
    Write32(&file[kCounts + 4], blank << 16 | value_count_);
    Write32(&file[kCounts + 8], kFileSize);

    at = kValues;
    for (const Value& value : values_) {
        const std::size_t size = value.data.size() + kValueExtra;
        Write32(&file[at], offsets[value.key]);
        Write16(&file[at + 6], value.data.size());
        file[at + 8] = static_cast<std::uint8_t>(value.type);
        std::ranges::copy(value.data, file.begin() + static_cast<std::ptrdiff_t>(at + 9));
        Write16(&file[at + 4], Checksum(std::span(file).subspan(at, size)));
        at += size;
    }
    WriteEnd(&file[at], at - kValues);
    return file;
}

bool Registry::AddFolder(std::string_view path) { return Add(path, Type::Binary, {}); }
bool Registry::AddInt(std::string_view path, std::uint32_t value) {
    return Add(path, Type::Int, Bytes(value));
}
bool Registry::AddString(std::string_view path, std::string_view value) {
    return Add(path, Type::String, Bytes(value));
}

void Registry::AddFolders(std::string_view path) {
    for (auto end = path.find('/', 1); end != path.npos; end = path.find('/', end + 1)) {
        AddFolder(path.substr(0, end));
    }
}

std::vector<std::string> Registry::Paths() const {
    std::vector<std::string> paths;
    for (const Key& key : keys_) paths.push_back(key.path);
    return paths;
}

// 0x531344 and 0x530FD4. A folder is stored as a binary key without a value.
bool Registry::Add(std::string_view path, Type type, std::span<const std::uint8_t> data) {
    if (!path.starts_with('/') || path.size() > kMaxPath || data.size() > kMaxValue || Has(path) ||
        kKeys + key_bytes_ + path.size() + kKeyExtra + kEndSize > kKeysLimit) {
        return false;
    }
    if (type != Type::Binary &&
        value_bytes_ + data.size() + kValueExtra + kEndSize > kFileSize - kValues) {
        return false;
    }
    keys_.push_back({std::string(path), static_cast<std::uint8_t>(type)});
    key_bytes_ += path.size() + kKeyExtra;
    if (type != Type::Binary) {
        values_.push_back({keys_.size() - 1, type, {data.begin(), data.end()}});
        value_bytes_ += data.size() + kValueExtra;
    }
    return true;
}

bool Registry::SetInt(std::string_view path, std::uint32_t value) {
    return Set(path, Type::Int, Bytes(value));
}
bool Registry::SetString(std::string_view path, std::string_view value) {
    return Set(path, Type::String, Bytes(value));
}

// 0x531EA4. A number replaces a number where it is; anything else moves to the end.
bool Registry::Set(std::string_view path, Type type, std::span<const std::uint8_t> data) {
    const std::size_t key = Find(path);
    if (key == keys_.size() || data.size() > kMaxValue) return false;
    Value* const before = FindValue(key);
    if (before && type == Type::Int && before->data.size() == data.size()) {
        before->type = type;
        before->data.assign(data.begin(), data.end());
        return true;
    }
    const std::size_t freed = before ? before->data.size() + kValueExtra : 0;
    const std::size_t bytes = value_bytes_ - freed + data.size() + kValueExtra;
    if (bytes + kEndSize > kFileSize - kValues) return false;
    if (before) values_.erase(values_.begin() + (before - values_.data()));
    values_.push_back({key, type, {data.begin(), data.end()}});
    value_bytes_ = bytes;
    return true;
}

std::size_t Registry::Find(std::string_view path) const {
    return static_cast<std::size_t>(std::ranges::find(keys_, path, &Key::path) - keys_.begin());
}

const Registry::Value* Registry::FindValue(std::size_t key) const {
    const auto found = std::ranges::find(values_, key, &Value::key);
    return found == values_.end() ? nullptr : &*found;
}
Registry::Value* Registry::FindValue(std::size_t key) {
    return const_cast<Value*>(std::as_const(*this).FindValue(key));
}

bool Registry::Has(std::string_view path) const { return Find(path) != keys_.size(); }

std::expected<std::uint32_t, std::string> Registry::GetInt(std::string_view path) const {
    const Value* const value = FindValue(Find(path));
    if (!value || value->type != Type::Int || value->data.size() != 4) {
        return std::unexpected(std::format("{} is not a number", path));
    }
    return Read32(value->data.data());
}

std::expected<std::string, std::string> Registry::GetString(std::string_view path) const {
    const Value* const value = FindValue(Find(path));
    if (!value || value->type != Type::String) {
        return std::unexpected(std::format("{} is not a string", path));
    }
    return std::string(value->data.begin(), value->data.end());
}

void Registry::FinishNew() {
    for (Key& key : keys_) key.kind = 0;
    key_count_ = static_cast<std::uint16_t>(keys_.size());
    value_count_ = static_cast<std::uint16_t>(values_.size());
}

}  // namespace xmw
