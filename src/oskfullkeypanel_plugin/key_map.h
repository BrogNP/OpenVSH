#pragma once

#include "paf/key_repeat.h"

#include <string_view>

namespace osk {

// What the keys type, by the numbers of the table at 0x43E60.
enum class Layout { Abc = 1, Numbers = 3, Url = 4, English = 9, Accent = 27 };

// Keys 0 to 49 are five rows of ten characters, the last of them for other languages.
enum Key : int {
    kSymbols = 50, kBlank = 51, kAccent = 52, kShift = 53, kDelete = 54, kSpace = 55,
    kReturn = 56, kUp = 57, kDown = 58, kLeft = 59, kRight = 60, kPhone = 61, kOption = 62,
    kInputMode = 63, kEnter = 64, kCopy = 65, kPaste = 66, kNoKey = 67,
};
inline constexpr int kCharacterKeys = 50, kKeys = 67;

// 0 if the key types nothing in this layout.
char16_t Character(Layout layout, bool shift, int key);
// Whether the focus can go there. 0x70C.
bool IsUsable(Layout layout, int key);

// Which symbols the palette offers, in rows of seven. 0x443B0 and 0x443B4.
std::u16string_view Symbols(Layout layout);
inline constexpr int kSymbolColumns = 7, kSymbolRows = 7;

// Where the focus is among the keys. Some are two columns wide.
class KeyFocus {
public:
    int key() const;
    // The key it was on before, which decides the way out of a wide key.
    int before() const { return before_; }
    void Place(int row, int column, int before = -1);
    // After a change of layout: off a key that is gone. 0x1D278.
    void Check(Layout layout);
    // Whether it went to another key. A held button stops at the edges. 0x26AF8.
    bool Move(paf::Keycode direction, Layout layout, bool held);

private:
    int row_ = 2, column_ = 4, before_ = -1;
};

// The same for the palette, which scrolls. 0x38A2C, 0x388FC, 0x38B50 and 0x38DB0.
class SymbolFocus {
public:
    explicit SymbolFocus(int count) : count_(count) {}
    int current() const { return first_ * kSymbolColumns + cell_; }
    int cell() const { return cell_; }   // on the screen
    int first() const { return first_; }  // row on the screen
    int rows() const { return (count_ + kSymbolColumns - 1) / kSymbolColumns; }
    int visible() const { return rows() < kSymbolRows ? rows() : kSymbolRows; }
    bool Move(paf::Keycode direction, bool held);

private:
    bool Exists(int cell) const { return first_ * kSymbolColumns + cell < count_; }

    int count_;
    int first_ = 0, cell_ = 0;
};

}  // namespace osk
