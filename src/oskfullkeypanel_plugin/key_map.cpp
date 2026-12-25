#include "oskfullkeypanel_plugin/key_map.h"

#include <array>
#include <cstddef>

namespace osk {
namespace {

using paf::Keycode;

// Rows of ten, without and with shift. A space stands for a key without a character.
struct Characters {
    std::u16string_view plain, shifted;
};
constexpr Characters kEnglish{u"1234567890qwertyuiopasdfghjkl'zxcvbnm,.?",
                              u"!@#$%^&*()QWERTYUIOPASDFGHJKL\"ZXCVBNM-_/"};
constexpr Characters kUrl{u"1234567890qwertyuiopasdfghjkl-zxcvbnm/._",
                          u"!@#$%~&*;+QWERTYUIOPASDFGHJKL=ZXCVBNM:,?"};
constexpr Characters kNumbers{u"       123       456       789        0 ",
                              u"       123       456       789        0 "};
constexpr Characters kAccents{
    u"\u00E0\u00E1\u00E2\u00E3\u00E4\u00E5\u00E6\u00E7[]"
    u"\u00E8\u00E9\u00EA\u00EB\u00EC\u00ED\u00EE\u00EF;:"
    u"\u00F1\u00F2\u00F3\u00F4\u00F5\u00F6\u00F8\u0153`\u00A1"
    u"\u00DF\u00F9\u00FA\u00FB\u00FC\u00FD\u00FF,.\u00BF",
    u"\u00C0\u00C1\u00C2\u00C3\u00C4\u00C5\u00C6\u00C7<>"
    u"\u00C8\u00C9\u00CA\u00CB\u00CC\u00CD\u00CE\u00CF=+"
    u"\u00D1\u00D2\u00D3\u00D4\u00D5\u00D6\u00D8\u0152~\""
    u"\u00DF\u00D9\u00DA\u00DB\u00DC\u00DD\u0178-_/"};
static_assert(kEnglish.plain.size() == 40 && kEnglish.shifted.size() == 40);
static_assert(kUrl.plain.size() == 40 && kUrl.shifted.size() == 40);
static_assert(kNumbers.plain.size() == 40 && kNumbers.shifted.size() == 40);
static_assert(kAccents.plain.size() == 40 && kAccents.shifted.size() == 40);

constexpr std::u16string_view kSymbolList =
    u"!\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~"
    u"\u00A1\u00BF\u00B4\u2018\u2019\u201A\u201C\u201D\u201E\u00B0\u2039\u203A\u00AB\u00BB"
    u"\u00AA\u00BA\u00D7\u00F7\u00A4\u00A2\u20AC\u00A3\u00A5\u00A7\u00A6\u00B5";
constexpr std::size_t kPlainSymbols = 32;

// 0x41C80.
constexpr int kRows = 7, kColumns = 12;
constexpr std::array<std::array<int, kColumns>, 2> kFunctionRows{{
    {50, 51, 52, 53, 54, 54, 55, 55, 56, 56, kNoKey, kNoKey},
    {57, 58, 59, 60, 61, 62, 63, 63, 64, 64, 65, 66},
}};

int KeyAt(int row, int column) {
    if (row >= 5) return kFunctionRows[static_cast<std::size_t>(row - 5)]
                                      [static_cast<std::size_t>(column)];
    return column < 10 ? row * 10 + column : static_cast<int>(kNoKey);
}

// The other column of a wide key, or the same one.
int OtherColumn(int row, int column) {
    for (const int other : {column - 1, column + 1}) {
        if (other >= 0 && other < kColumns && KeyAt(row, other) == KeyAt(row, column)) return other;
    }
    return column;
}

int Step(int value, int by, int count) { return (value + by + count) % count; }

}  // namespace

char16_t Character(Layout layout, bool shift, int key) {
    if (key < 0 || key >= 40) return 0;
    const Characters& characters = layout == Layout::Accent    ? kAccents
                                   : layout == Layout::Numbers ? kNumbers
                                   : layout == Layout::Url     ? kUrl
                                                               : kEnglish;
    const char16_t c = (shift ? characters.shifted : characters.plain)[static_cast<std::size_t>(key)];
    return c == u' ' ? u'\0' : c;
}

bool IsUsable(Layout layout, int key) {
    if (key >= kCharacterKeys) return key < kNoKey;
    return Character(layout, false, key) != 0;
}

std::u16string_view Symbols(Layout layout) {
    return layout == Layout::Accent ? kSymbolList : kSymbolList.substr(0, kPlainSymbols);
}

int KeyFocus::key() const { return KeyAt(row_, column_); }

void KeyFocus::Place(int row, int column, int before) {
    row_ = row;
    column_ = column;
    before_ = before;
}

void KeyFocus::Check(Layout layout) {
    if (IsUsable(layout, key())) return;
    if (layout == Layout::Numbers) return Place(1, 8, key());
    Place(2, 4, key());
}

bool KeyFocus::Move(Keycode direction, Layout layout, bool held) {
    const int from = key();
    int row = row_, column = column_;
    bool wrapped = false;
    if (direction == Keycode::Left || direction == Keycode::Right) {
        const int by = direction == Keycode::Left ? -1 : 1;
        do {
            const int next = Step(column, by, kColumns);
            wrapped |= next != column + by;
            column = next;
        } while (!IsUsable(layout, KeyAt(row, column)) || (KeyAt(row, column) == from && column != column_));
    } else if (direction == Keycode::Up || direction == Keycode::Down) {
        const int by = direction == Keycode::Up ? -1 : 1;
        // Down from the wide keys of the last row does not try their other half.
        const int other = by > 0 && row_ == kRows - 1 ? column_ : OtherColumn(row_, column_);
        for (;;) {
            const int next = Step(row, by, kRows);
            wrapped |= next != row + by;
            row = next;
            if (IsUsable(layout, KeyAt(row, column))) break;
            if (IsUsable(layout, KeyAt(row, other))) {
                column = other;
                break;
            }
        }
        // A wide key is left on its right half, unless it was entered on the left one
        // from the same side. Down from the two on the right keeps the column.
        const bool up = direction == Keycode::Up;
        if (from == kDelete || (up && (from == kSpace || from == kReturn))) {
            const int right = from == kDelete ? 5 : from == kSpace ? 7 : 9;
            const int above = 30 + right - 1;
            const bool back = from == kDelete
                                  ? before_ == kPhone || (before_ == above && (!up || row == 3))
                                  : before_ == above && row == 3;
            const int wanted = back ? right - 1 : right;
            // The console can end up on a key without a character here (0 to the
            // right of it in the layout for numbers). We stay on the one it found.
            if (IsUsable(layout, KeyAt(row, wanted))) column = wanted;
        }
    }
    if ((held && wrapped) || KeyAt(row, column) == from) return false;
    Place(row, column, from);
    return true;
}

bool SymbolFocus::Move(Keycode direction, bool held) {
    constexpr int kWide = kSymbolColumns;
    const int column = cell_ % kWide, row = cell_ / kWide;
    const int before = current();
    const int last_first = rows() - visible();
    if (direction == Keycode::Left) {
        if (column > 0) {
            --cell_;
        } else {
            if (held) return false;
            cell_ += kWide - 1;
            while (!Exists(cell_)) --cell_;
        }
    } else if (direction == Keycode::Right) {
        if (column < kWide - 1 && Exists(cell_ + 1)) {
            ++cell_;
        } else {
            if (held) return false;
            cell_ -= column;
        }
    } else if (direction == Keycode::Down) {
        if (row + 1 < visible() && Exists(cell_ + kWide)) {
            cell_ += kWide;
        } else if (first_ < last_first) {
            ++first_;
            // Without a symbol below it stays on the same one, which moved up.
            if (!Exists(cell_)) cell_ -= kWide;
        } else {
            if (held) return false;
            first_ = 0;
            cell_ = column;
        }
    } else if (direction == Keycode::Up) {
        if (row > 0) {
            cell_ -= kWide;
        } else if (first_ > 0) {
            --first_;
        } else {
            if (held) return false;
            first_ = last_first;
            cell_ = (visible() - 1) * kWide + column;
            while (!Exists(cell_)) cell_ -= kWide;
        }
    }
    return current() != before;
}

}  // namespace osk
