#include "paf/rco.h"

#include <zlib.h>

#include <algorithm>
#include <format>
#include <stdexcept>

namespace paf {
namespace {

using Bytes = std::span<const std::uint8_t>;

constexpr std::uint32_t kNone = 0xFFFFFFFF;
constexpr std::size_t kHeaderSize = 0xA4;
constexpr std::size_t kNodeSize = 0x28;
constexpr int kMaxDepth = 64;
constexpr std::size_t kMaxInflated = 256u << 20;

// Header word indices.
enum HeaderField { Version = 1, Compression = 3, MainTable = 4, Texts = 14, Labels = 16, Events = 18, Images = 32, Sounds = 34 };

std::uint16_t Read16(Bytes data, std::size_t offset) {
    if (offset > data.size() || data.size() - offset < 2) throw std::runtime_error("truncated");
    return static_cast<std::uint16_t>(data[offset] << 8 | data[offset + 1]);
}

std::uint32_t Read32(Bytes data, std::size_t offset) {
    return static_cast<std::uint32_t>(Read16(data, offset)) << 16 | Read16(data, offset + 2);
}

Bytes Slice(Bytes data, std::size_t offset, std::size_t size) {
    if (offset > data.size() || data.size() - offset < size) {
        throw std::runtime_error("data range outside file");
    }
    return data.subspan(offset, size);
}

std::vector<std::uint8_t> Inflate(Bytes packed, std::size_t size) {
    if (size > kMaxInflated) throw std::runtime_error("unreasonable unpacked size");
    std::vector<std::uint8_t> out(size);
    uLongf written = static_cast<uLongf>(size);
    if (uncompress(out.data(), &written, packed.data(), static_cast<uLong>(packed.size())) != Z_OK ||
        written != size) {
        throw std::runtime_error("zlib data is damaged");
    }
    return out;
}

struct TreeReader {
    Bytes image;  // header plus unpacked tree; offsets in the header index this
    std::size_t labels;
    std::size_t label_size;
    std::vector<Rco::Node>& nodes;

    std::string Label(std::uint32_t offset) const {
        if (offset == kNone) return {};
        const Bytes table = Slice(image, labels, label_size);
        if (offset >= table.size()) throw std::runtime_error("label outside table");
        const auto begin = table.begin() + offset;
        const auto end = std::find(begin, table.end(), std::uint8_t{0});
        if (end == table.end()) throw std::runtime_error("unterminated label");
        return {begin, end};
    }

    // `end` is where this node's subtree stops: the next sibling, or the
    // parent's end for a last child.
    std::uint32_t Read(std::size_t at, std::size_t end, int depth) {
        if (depth > kMaxDepth) throw std::runtime_error("tree too deep");
        if (at > end || end - at < kNodeSize) throw std::runtime_error("node outside tree");
        const std::uint32_t child_count = Read32(image, at + 0x10);
        const std::size_t first_child = at + Read32(image, at + 0x0C);
        const std::size_t data_end = child_count ? first_child : end;
        if (data_end < at + kNodeSize || data_end > end) throw std::runtime_error("bad node size");

        const auto index = static_cast<std::uint32_t>(nodes.size());
        const Bytes data = Slice(image, at + kNodeSize, data_end - at - kNodeSize);
        nodes.push_back({Read16(image, at), Label(Read32(image, at + 4)),
                         {data.begin(), data.end()}, {}, static_cast<std::uint32_t>(at)});

        std::size_t child = first_child;
        for (std::uint32_t i = 0; i < child_count; ++i) {
            const std::uint32_t step = Read32(image, child + 0x14);
            const bool last = i + 1 == child_count;
            if (last != (step == 0)) throw std::runtime_error("sibling count mismatch");
            if (child - Read32(image, child + 0x1C) != at) throw std::runtime_error("bad parent");
            const std::size_t child_end = last ? end : child + step;
            if (child_end > end) throw std::runtime_error("sibling outside parent");
            const std::uint32_t child_index = Read(child, child_end, depth + 1);
            nodes[index].children.push_back(child_index);
            child = child_end;
        }
        return index;
    }
};

}  // namespace

std::uint16_t Rco::Node::U16(std::size_t offset) const { return Read16(data, offset); }
std::uint32_t Rco::Node::U32(std::size_t offset) const { return Read32(data, offset); }

std::expected<Rco, std::string> Rco::Parse(std::span<const std::uint8_t> file) try {
    constexpr std::uint8_t magic[4] = {'F', 'R', 'P', 0};
    if (file.size() < kHeaderSize || !std::equal(magic, magic + 4, file.begin())) {
        return std::unexpected("not a PS3 RCO file");
    }
    const auto field = [&](std::size_t index) { return Read32(file, index * 4); };
    if (field(Version) != 0x130) {
        return std::unexpected(std::format("unsupported RCO version {:#x}", field(Version)));
    }

    std::size_t tree_end = 0;  // in the file, when the tree is compressed
    std::vector<std::uint8_t> image(file.begin(), file.begin() + kHeaderSize);
    switch (field(Compression)) {
        case 0x00: image.assign(file.begin(), file.end()); break;
        case 0x10: {
            const auto tree = Inflate(Slice(file, kHeaderSize + 12, Read32(file, kHeaderSize)),
                                      Read32(file, kHeaderSize + 4));
            image.insert(image.end(), tree.begin(), tree.end());
            tree_end = kHeaderSize + 12 + Read32(file, kHeaderSize);
            break;
        }
        default:
            return std::unexpected(
                std::format("unsupported RCO compression {:#x}", field(Compression)));
    }

    // The tree ends where the first pointer or string table begins.
    const std::size_t root = field(MainTable);
    std::size_t end = image.size();
    for (std::size_t i = Labels; i < Images; i += 2) {
        if (field(i) != kNone && field(i) > root) end = std::min<std::size_t>(end, field(i));
    }

    Rco rco;
    TreeReader{image, field(Labels), field(Labels + 1), rco.nodes_}.Read(root, end, 0);
    const Bytes labels = Slice(image, field(Labels), field(Labels + 1));
    rco.labels_.assign(labels.begin(), labels.end());
    if (field(Events) != kNone) {
        const Bytes events = Slice(image, field(Events), field(Events + 1));
        rco.events_.assign(events.begin(), events.end());
    }
    // One block per language follows the tree: language, format, distance to the
    // next block, packed size, size.
    if (tree_end && rco.Find(TextLanguage)) {
        std::size_t at = (tree_end + 3) & ~std::size_t{3};
        while (true) {
            const Bytes packed = Slice(file, at + 16, Read32(file, at + 8));
            rco.texts_.push_back({Read16(file, at), Read32(file, at + 12),
                                  {packed.begin(), packed.end()}});
            const std::uint32_t step = Read32(file, at + 4);
            if (step == 0) break;
            if (step < 16) throw std::runtime_error("bad text block size");
            at += step;
        }
    }
    if (!tree_end && field(Texts) != kNone) {
        const Bytes texts = Slice(file, field(Texts), field(Texts + 1));
        rco.plain_texts_.assign(texts.begin(), texts.end());
    }
    if (field(Images) != kNone) {
        const Bytes images = Slice(file, field(Images), field(Images + 1));
        rco.images_.assign(images.begin(), images.end());
    }
    if (field(Sounds) != kNone) {
        const Bytes sounds = Slice(file, field(Sounds), field(Sounds + 1));
        rco.sounds_.assign(sounds.begin(), sounds.end());
    }
    return rco;
} catch (const std::exception& error) {
    return std::unexpected(std::string(error.what()));
}

const Rco::Node* Rco::Find(std::uint16_t type, std::string_view name) const {
    const auto found = std::ranges::find_if(nodes_, [&](const Node& node) {
        return node.type == type && (name.empty() || node.name == name);
    });
    return found == nodes_.end() ? nullptr : &*found;
}

std::expected<std::vector<std::uint8_t>, std::string> Rco::TextureData(const Node& texture) const
    try {
    if (texture.type != Texture) return std::unexpected("not a texture node");
    // Format, compression, packed size, offset, count, then the unpacked size
    // when compressed. Bit 0x100 of compression is set on some entries; its
    // meaning is unknown and it does not affect decoding.
    const unsigned compression = texture.U16(2) & 0xFF;
    const Bytes packed = Slice(images_, texture.U32(8), texture.U32(4));
    if (compression == 0) return std::vector<std::uint8_t>(packed.begin(), packed.end());
    if (compression == 1) return Inflate(packed, texture.U32(16));
    return std::unexpected(std::format("unsupported texture compression {}", compression));
} catch (const std::exception& error) {
    return std::unexpected(std::string(error.what()));
}

std::expected<std::vector<std::vector<std::uint8_t>>, std::string> Rco::SoundData(
    const Node& sound) const try {
    if (sound.type != Sound) return std::unexpected("not a sound node");
    // Format, channel count, total size, offset, then size and offset of each
    // channel. A channel is a VAG file, whose header the firmware skips.
    constexpr std::size_t kVagHeader = 0x30;
    if (sound.U16(0) != 1) return std::unexpected("unsupported sound format");
    const unsigned count = sound.U16(2) >> 8;
    if (count < 1 || count > 2) return std::unexpected("unsupported number of sound channels");
    std::vector<std::vector<std::uint8_t>> channels;
    for (std::size_t i = 0; i < count; ++i) {
        const Bytes file = Slice(sounds_, sound.U32(16 + 8 * i), sound.U32(12 + 8 * i));
        const Bytes data = Slice(file, kVagHeader, file.size() - std::min(file.size(), kVagHeader));
        channels.emplace_back(data.begin(), data.end());
    }
    return channels;
} catch (const std::exception& error) {
    return std::unexpected(std::string(error.what()));
}

std::expected<std::u16string, std::string> Rco::Text(std::uint16_t language,
                                                     std::string_view name) const {
    return TextAt(language, name, 0);
}

// A reference of kind 0x401, then the string's place in the table.
std::expected<std::u16string, std::string> Rco::TextOf(std::uint16_t language,
                                                       const Node& node,
                                                       std::size_t offset) const {
    if (node.data.size() < offset + 8 || node.U16(offset) != 0x401) return {};
    return TextAt(language, {}, node.U32(offset + 4));
}

// By name, or by place if there is no name.
std::expected<std::u16string, std::string> Rco::TextAt(std::uint16_t language,
                                                       std::string_view name,
                                                       std::uint32_t index) const try {
    const auto block = std::ranges::find(texts_, language, &TextBlock::language);
    if (block == texts_.end() && plain_texts_.empty()) {
        return std::unexpected(std::format("no text for language {}", language));
    }
    for (const Node& node : nodes_) {
        // Language, format (1 is UTF-16), count, then label, size and offset.
        if (node.type != TextLanguage || node.U16(0) != language) continue;
        if (node.U16(2) != 1) return std::unexpected("unsupported text format");
        const std::uint32_t count = node.U32(4);
        for (std::uint32_t i = name.empty() ? index : 0; i < count; ++i) {
            const std::size_t entry = 8 + std::size_t{12} * i;
            const std::uint32_t label = node.U32(entry);
            // The table's strings all end in a zero, so comparing one more byte
            // than the name is enough.
            if (!name.empty() &&
                (label >= labels_.size() || labels_.size() - label <= name.size() ||
                 !std::equal(name.begin(), name.end(), labels_.begin() + label) ||
                 labels_[label + name.size()] != 0)) {
                continue;
            }
            const auto strings = block == texts_.end() ? plain_texts_
                                                       : Inflate(block->packed, block->size);
            const Bytes bytes = Slice(strings, node.U32(entry + 8), node.U32(entry + 4));
            std::u16string text;
            for (std::size_t at = 0; at + 1 < bytes.size(); at += 2) {
                const char16_t unit = Read16(bytes, at);
                if (unit == 0) break;
                text.push_back(unit);
            }
            return text;
        }
    }
    return std::unexpected(name.empty() ? std::format("no text number {}", index)
                                        : std::format("no text named {}", name));
} catch (const std::exception& error) {
    return std::unexpected(std::string(error.what()));
}

const Rco::Node* Rco::TextureOf(const Node& node, std::size_t offset) const {
    if (node.data.size() < offset + 8 || node.U16(offset) != 0x402) return nullptr;
    const auto found = std::ranges::find(nodes_, node.U32(offset + 4), &Node::place);
    return found == nodes_.end() || found->type != Texture ? nullptr : &*found;
}

// A reference is a kind, 0x400 for an event, then an offset.
std::string Rco::EventName(const Node& node, std::size_t offset) const {
    if (node.data.size() < offset + 8 || node.U16(offset) != 0x400) return {};
    const std::uint32_t name = node.U32(offset + 4);
    if (name >= events_.size()) return {};
    const auto begin = events_.begin() + name;
    return {begin, std::find(begin, events_.end(), std::uint8_t{0})};
}

}  // namespace paf
