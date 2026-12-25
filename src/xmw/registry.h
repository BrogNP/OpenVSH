#pragma once

#include "paf/export.h"

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace xmw {

// The contents of xRegistry.sys: keys such as /setting/system/language, each with
// a number, a string, some bytes or nothing. vsh.elf: xmw::Registry, and the
// xRegistry functions from 0x514224. docs/research/registry.md has the format.
class PAF_API Registry {
public:
    enum class Type : std::uint8_t { None = 0, Int = 1, String = 2, Binary = 3 };

    // Reads a file. Any damage makes the whole file unusable, as on the console.
    static std::expected<Registry, std::string> Parse(std::span<const std::uint8_t> file);
    std::vector<std::uint8_t> Serialize() const;

    // A new key, or false if it exists or does not fit. The folders above it are
    // keys of their own, which are not added. 0x5145A8.
    bool AddFolder(std::string_view path);
    bool AddInt(std::string_view path, std::uint32_t value);
    bool AddString(std::string_view path, std::string_view value);
    // The folders above a key, as far as they are missing. 0x488DE8.
    void AddFolders(std::string_view path);

    // False if there is no such key, or the value does not fit. 0x514AFC.
    bool SetInt(std::string_view path, std::uint32_t value);
    bool SetString(std::string_view path, std::string_view value);

    bool Has(std::string_view path) const;
    std::vector<std::string> Paths() const;  // of every key
    // An error for a key that is missing or of another type. 0x514C04.
    std::expected<std::uint32_t, std::string> GetInt(std::string_view path) const;
    std::expected<std::string, std::string> GetString(std::string_view path) const;

    // Ends the making of a new registry: the header keeps the number of keys and
    // values there are now, and these keys do not say what they hold. 0x52D088.
    void FinishNew();

private:
    struct Key {
        std::string path;
        std::uint8_t kind = 0;  // as stored: a Type, or 0
    };
    struct Value {
        std::size_t key = 0;
        Type type = Type::None;
        std::vector<std::uint8_t> data;
    };

    std::size_t Find(std::string_view path) const;  // keys_.size() if missing
    Value* FindValue(std::size_t key);
    const Value* FindValue(std::size_t key) const;
    bool Add(std::string_view path, Type type, std::span<const std::uint8_t> data);
    bool Set(std::string_view path, Type type, std::span<const std::uint8_t> data);

    std::vector<Key> keys_;
    std::vector<Value> values_;  // in file order
    std::size_t key_bytes_ = 0, value_bytes_ = 0;
    std::uint16_t key_count_ = 0, value_count_ = 0;  // in the header
};

}  // namespace xmw
