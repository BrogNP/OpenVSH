#include "paf/unicode.h"

#include <array>
#include <cstddef>

namespace paf {

std::optional<std::u16string> Utf16(std::string_view utf8) {
    // The least that each length may hold, so that nothing has two spellings.
    constexpr std::array<char32_t, 4> kLeast{0, 0x80, 0x800, 0x10000};
    std::u16string text;
    for (std::size_t i = 0; i < utf8.size();) {
        const auto first = static_cast<unsigned char>(utf8[i]);
        const std::size_t more = first < 0x80             ? 0
                                 : (first & 0xE0) == 0xC0 ? 1
                                 : (first & 0xF0) == 0xE0 ? 2
                                 : (first & 0xF8) == 0xF0 ? 3
                                                          : 4;
        if (more == 4 || utf8.size() - i <= more) return {};
        char32_t code = more == 0 ? first : first & (0x3F >> more);
        for (std::size_t k = 1; k <= more; ++k) {
            const auto next = static_cast<unsigned char>(utf8[i + k]);
            if ((next & 0xC0) != 0x80) return {};
            code = code << 6 | (next & 0x3F);
        }
        if (code < kLeast[more] || code > 0x10FFFF || (code >= 0xD800 && code < 0xE000)) return {};
        if (code >= 0x10000) {
            text += static_cast<char16_t>(0xD800 + ((code - 0x10000) >> 10));
            text += static_cast<char16_t>(0xDC00 + ((code - 0x10000) & 0x3FF));
        } else {
            text += static_cast<char16_t>(code);
        }
        i += more + 1;
    }
    return text;
}

std::string Utf8(std::u16string_view utf16) {
    std::string out;
    for (std::size_t i = 0; i < utf16.size(); ++i) {
        std::uint32_t code = utf16[i];
        if (code >= 0xD800 && code < 0xE000) {
            const bool pair = code < 0xDC00 && i + 1 < utf16.size() && utf16[i + 1] >= 0xDC00 &&
                              utf16[i + 1] < 0xE000;
            code = pair ? 0x10000 + ((code - 0xD800) << 10) + (utf16[++i] - 0xDC00) : u'?';
        }
        const auto put = [&](std::uint32_t byte) { out += static_cast<char>(byte); };
        const auto rest = [&](int shift) { put(0x80 | ((code >> shift) & 0x3F)); };
        if (code < 0x80) {
            put(code);
        } else if (code < 0x800) {
            put(0xC0 | (code >> 6));
            rest(0);
        } else if (code < 0x10000) {
            put(0xE0 | (code >> 12));
            rest(6);
            rest(0);
        } else {
            put(0xF0 | (code >> 18));
            rest(12);
            rest(6);
            rest(0);
        }
    }
    return out;
}

}  // namespace paf
