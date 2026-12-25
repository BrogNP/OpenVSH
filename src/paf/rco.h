#pragma once

#include "paf/export.h"

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace paf {

// Reader for PS3 RCO resources (big-endian, version 0x130).
class PAF_API Rco {
public:
    enum Type : std::uint16_t {
        Root = 0x101,
        TextTable = 0x300,
        TextLanguage = 0x301,
        TextureTable = 0x400,
        Texture = 0x401,
        SoundTable = 0x600,
        Sound = 0x601,
        ObjectTable = 0x800,
        Page = 0x801,
        Plane = 0x802,
        Button = 0x803,
        XMenu = 0x804,
        XList = 0x805,
        XmList = 0x806,  // a list on its own, as in the settings
        MenuList = 0x809,
        MenuItem = 0x80A,
        TextBox = 0x80D,
        Group = 0x812,
        CheckBoxList = 0x81C,
        EditBox = 0x81F,
        AnimationTable = 0x900,
        Animation = 0x901,
        AnimationFade = 0x906,
        AnimationDelay = 0x907,
        AnimationEvent = 0x908,
    };

    struct Node {
        std::uint16_t type;
        std::string name;                 // empty when unnamed
        std::vector<std::uint8_t> data;   // type-specific attributes, big-endian
        std::vector<std::uint32_t> children;
        std::uint32_t place = 0;          // in the file, which references use

        std::uint16_t U16(std::size_t offset) const;
        std::uint32_t U32(std::size_t offset) const;
    };

    static std::expected<Rco, std::string> Parse(std::span<const std::uint8_t> file);

    const Node& root() const { return nodes_.front(); }
    const Node& node(std::uint32_t index) const { return nodes_[index]; }
    std::span<const Node> nodes() const { return nodes_; }

    // First node with this type, and this name when one is given.
    const Node* Find(std::uint16_t type, std::string_view name = {}) const;

    // The stored image file: GIM, PNG or JPEG.
    std::expected<std::vector<std::uint8_t>, std::string> TextureData(const Node& texture) const;

    // The channels of a sound, each PlayStation ADPCM at 48 kHz. 0x35DBC0.
    std::expected<std::vector<std::vector<std::uint8_t>>, std::string> SoundData(
        const Node& sound) const;

    // A string from the text table of a language, for example msg_user in 1.
    std::expected<std::u16string, std::string> Text(std::uint16_t language,
                                                    std::string_view name) const;

    // The string that a node refers to at `offset`, such as the text of a menu's item.
    // Empty if it refers to none.
    std::expected<std::u16string, std::string> TextOf(std::uint16_t language,
                                                      const Node& node,
                                                      std::size_t offset = 0) const;

    // The texture that a widget's reference at `offset` means, or null.
    const Node* TextureOf(const Node& node, std::size_t offset) const;

    // What a node's reference at `offset` calls, for example
    // native:/anim_coldboot_ShowGUI. Empty if it names nothing.
    std::string EventName(const Node& node, std::size_t offset = 0) const;

private:
    std::expected<std::u16string, std::string> TextAt(std::uint16_t language,
                                                      std::string_view name,
                                                      std::uint32_t index) const;

    // The strings of one language: a UTF-16 block the text nodes point into.
    struct TextBlock {
        std::uint16_t language;
        std::uint32_t size;  // unpacked
        std::vector<std::uint8_t> packed;
    };

    std::vector<Node> nodes_;
    std::vector<std::uint8_t> labels_;
    std::vector<std::uint8_t> events_;  // strings, each ended by a zero
    std::vector<TextBlock> texts_;
    std::vector<std::uint8_t> plain_texts_;  // of every language, in a file that is not packed
    std::vector<std::uint8_t> images_;
    std::vector<std::uint8_t> sounds_;
};

}  // namespace paf
