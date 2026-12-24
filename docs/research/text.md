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

## Not done

- The language is fixed to US English until the registry exists.
- Theme fonts (families 3 to 5), the Chinese fonts, shadows and line wrapping.
