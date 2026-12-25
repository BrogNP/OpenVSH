# Text and fonts

Status: static trace of 4.93 `vsh.elf`, `xmb_plugin`, `libfont` and `libfontFT`, ported to `src/paf/font.cpp` and `src/paf/rco.cpp`. Addresses are in `vsh.elf` unless another module is named.

## Strings

Strings live in RCO files. A `TextLanguage` node (`0x301`) holds a u16 language, a u16 format and a u32 count, then for each string its label offset, byte length and offset.

The text itself follows the compressed node tree, aligned to 4 bytes, as one zlib block per language:

| Type | Meaning |
|---|---|
| u16 | Language: 1 is US English, 2 French, 3 Spanish |
| u16 | Format: 1 is UTF-16 |
| u32 | Distance to the next block, 0 for the last |
| u32, u32 | Packed and unpacked size |

`View::GetString` is `0x35EAC0`. `xmb_plugin` loads view `explore_plugin` with `explore_plugin_full.rco` and takes the category names from it (`0x6DD4`, `0x4710`, names at `0x1A6CC`).

## Choosing a font

`0x37867C` maps a font family and the language to an index. The default family is 1 (`0x6FB0A4`), and startup sets the language (`0xD503C`, `0x37A6A0`). English gets font 5.

The table at `0x6FB268` has 28-byte rows. Font 5 is `libfont` set `0x219`. A character comes from the first of these files that has it:

1. `SCE-PS3-RD-R-LATIN2.TTF`
2. `SCE-PS3-NR-R-JPN.TTF`
3. `SCE-PS3-YG-R-KOR.TTF`
4. `SCE-PS3-NR-R-EXT.TTF`
5. `SCE-PS3-DH-R-CGB.TTF`

`libfont` stores the file names XORed with `0xFA`.

## Metrics and drawing

At 64 pixels, font 5 has an ascent of 66.875 and a line height of 86.59375. The ascent at another size is `int(size * 66.875) / 64`, with the fraction kept: 21.9375 at size 21.

The console renders through FreeType with no hinting and no embedded bitmaps (load flags `0xA`), and places each outline at a fraction of a pixel. Weight is 1 and slant 0 for the normal style. We use FreeType 2.13.3 the same way.

## Position and line breaks

`0x38DAD0` places text by its anchor (style `0x12`). The low digit is horizontal: 0 centre, 1 left, 2 right, 3 centre with the width of the words instead of the box. The high digit is vertical: 0 middle, `0x10` top, `0x20` bottom, `0x30` first baseline, `0x40` last baseline.

- Lines are **text size + line spacing** apart (`+0x208` is the size, from `0x37B998`), not one line height.
- The middle anchor puts the top edge at half that height, rounded up and then rounded to a whole pixel. The height of a line does not depend on its glyphs, so text looks slightly low; rows make up for it with a 5 pixel offset.

`0x393010` breaks lines. A character that would cross the width ends the line, and the break then moves back to the last allowed place:

- after a character in the table at `0x6FB120` (space, hyphen and most punctuation), or after any character from U+0250 up, other than U+0386 to U+04FF, that is not in the table at `0x6FB158`
- never before a character in the table at `0x6FB188`
- not after a full stop unless the next character is also in the first table

Without such a place the line is cut where it is full. Left-aligned text drops spaces at the end of a line.

## Glow

The glow behind a focused row's title is a second image, made from the coverage of each line (`0x3943A4`, `0x408544`) and drawn just before the text (`0x395B68`). Ported as `MakeTextGlow` in `src/paf/font.cpp`.

1. Halve the image. Each pixel is the sum of four, divided by 4 as an integer (`0x407928`).
2. Add 12 pixels on every side.
3. Blur along rows, then columns, with 25 weights (`0x407440`, `0x407D7C`). Weight i, from −12 to 12, is exp(t² / −0.56) × 2.5 / √6.3616 with t = i × 2.355 / 12. The outermost weight is subtracted from all of them, and they are then scaled to a sum of 1.
4. Multiply by 4, limit to 255 and drop the fraction.

The rectangle has the same centre as the line's image and is 47 pixels wider and taller (`0x3953D4`). It cuts 1.5 / width from the left and right of the texture (`0x394ECC`). It is white, with normal alpha blending. Its opacity is strength (style `0x43`) × the text's opacity, and below 0.03 it is not drawn. When it glows is in [widgets.md](widgets.md).

## Shadow

Menu lists draw a shadow below their text. It is made like the glow (`0x3943A4`), also at half size, but with 11 weights instead of 25 and no gain. Its rectangle is 17 pixels wider and taller than the line's image, with the same 1.5 / width cut. The colour is grey `0x40`, and it is subtracted from the picture (blend `0xB`). Ported as `MakeTextShadow` in `src/paf/font.cpp`. Its offsets are in [widgets.md](widgets.md).

Not done: the fade at the ends of clipped text, which needs scrolling titles.

## Not done

- Theme fonts (families 3 to 5), the Chinese fonts, wrapping for text that is not left aligned.

## Pictures in text

Characters `F400` to `F7FF` and `F880` to `F8BF` are pictures from `/dev_flash/vsh/resource/imagefont.bin` (`0x392B48`): the buttons of the controller (square is `F882`, L1 is `F888`) and small faces. A picture is as tall as the text size, moves the pen by its own width (`0x393010`) and is in the middle of the line's height (`0x394ECC`). The colour of the text does not count, only its opacity.

The file is big endian. The word at 4 is where the table is, and the half word at 2 how many entries it has. An entry has 16 bytes: offset, packed size, unpacked size, character, width, height and a flag that we do not use. It leads to a zlib stream (`0x380AF4`):

| Offset | |
|---|---|
| 3 | Number of frames |
| 4 | Not used by us |
| 6 | 12 bytes for each frame: offset, packed size, duration |
| after | 256 colours as R, G, B, A |

Each frame is a zlib stream of one byte per pixel (`0x380950`). We show only the first frame.
