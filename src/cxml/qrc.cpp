#include "cxml/qrc.h"

#include <zlib.h>

#include <algorithm>
#include <optional>
#include <stdexcept>

namespace cxml {
namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::uint32_t kPacked = 0x51524343;    // "QRCC"
constexpr std::uint32_t kUnpacked = 0x51524346;  // "QRCF"
constexpr std::size_t kMaxInflated = 256u << 20;
constexpr std::int32_t kNone = -1;

std::span<const std::uint8_t> Slice(std::span<const std::uint8_t> data, std::size_t offset,
                                    std::size_t size) {
    if (offset > data.size() || size > data.size() - offset) {
        throw std::runtime_error("reads past the end");
    }
    return data.subspan(offset, size);
}

std::uint32_t U32(std::span<const std::uint8_t> data, std::size_t offset) {
    const auto b = Slice(data, offset, 4);
    return std::uint32_t{b[0]} << 24 | std::uint32_t{b[1]} << 16 | std::uint32_t{b[2]} << 8 | b[3];
}

std::string Text(std::span<const std::uint8_t> data, std::size_t offset) {
    const auto rest = Slice(data, offset, data.size() - std::min(offset, data.size()));
    const auto end = std::ranges::find(rest, std::uint8_t{0});
    if (end == rest.end()) throw std::runtime_error("unterminated text");
    return {rest.begin(), end};
}

Bytes Inflate(std::span<const std::uint8_t> packed, std::size_t size) {
    if (size > kMaxInflated) throw std::runtime_error("unreasonable unpacked size");
    Bytes out(size);
    uLongf written = static_cast<uLongf>(size);
    if (uncompress(out.data(), &written, packed.data(), static_cast<uLong>(packed.size())) != Z_OK ||
        written != size) {
        throw std::runtime_error("zlib data is damaged");
    }
    return out;
}

}  // namespace

std::expected<Qrc, std::string> Qrc::Parse(std::span<const std::uint8_t> file) try {
    Bytes unpacked;
    if (U32(file, 0) == kPacked) {
        unpacked = Inflate(Slice(file, 8, file.size() - 8), U32(file, 4));
        file = unpacked;
    }
    if (U32(file, 0) != kUnpacked) return std::unexpected("not a QRC archive");

    // The header holds offset and size pairs: tree, ids, strings, ..., data.
    const auto tree = Slice(file, U32(file, 0x08), U32(file, 0x0C));
    const auto ids = Slice(file, U32(file, 0x10), U32(file, 0x14));
    const auto strings = Slice(file, U32(file, 0x18), U32(file, 0x1C));
    const auto data = Slice(file, U32(file, 0x30), U32(file, 0x34));

    Qrc qrc;
    // Nodes are seven words (name, attribute count, parent, previous, next, first
    // child, last child) and then four words per attribute.
    const auto table = static_cast<std::int32_t>(U32(tree, 0x14));  // <qrc>'s first child
    if (table == kNone) return qrc;
    std::size_t budget = tree.size() / 28;  // a damaged tree could loop
    for (auto at = static_cast<std::int32_t>(U32(tree, std::size_t(table) + 0x14)); at != kNone;
         at = static_cast<std::int32_t>(U32(tree, std::size_t(at) + 0x10))) {
        if (budget-- == 0) throw std::runtime_error("the file list loops");
        const auto node = static_cast<std::size_t>(at);
        if (Text(strings, U32(tree, node)) != "file") continue;
        std::optional<std::span<const std::uint8_t>> source;
        std::optional<std::uint32_t> inflated;
        std::string name;
        for (std::uint32_t i = 0; i < U32(tree, node + 4); ++i) {
            const std::size_t attribute = node + 0x1C + std::size_t{i} * 0x10;
            const std::string key = Text(strings, U32(tree, attribute));
            const std::uint32_t value = U32(tree, attribute + 8);
            if (key == "src") source = Slice(data, value, U32(tree, attribute + 12));
            if (key == "size") inflated = value;
            // An id entry starts with a reference back to its node.
            if (key == "id") name = Text(ids, std::size_t{value} + 4);
        }
        if (!source || name.empty()) throw std::runtime_error("a file has no name or data");
        qrc.files_[name] = inflated ? Inflate(*source, *inflated)
                                    : Bytes(source->begin(), source->end());
    }
    return qrc;
} catch (const std::runtime_error& error) {
    return std::unexpected(error.what());
}

const std::vector<std::uint8_t>* Qrc::Find(std::string_view name) const {
    const auto found = files_.find(name);
    return found == files_.end() ? nullptr : &found->second;
}

}  // namespace cxml
