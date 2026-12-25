# On-screen keyboard

Three modules make up the keyboard: `osk_plugin` is the window, `oskfullkeypanel_plugin` the full keyboard and `oskpanel_plugin` the phone keypad (not ported). Addresses are in the module that the section is about, unless they say vsh.elf.

## Opening

`user_plugin` `0x7B0` calls `PhWidget::BeginEditText` (vsh.elf `0x39A348`), which needs style `0x34`. It goes on through `0x377F00` to `Ime::OskCreateInputContext` (`0x40B9F8`, `0x40A5DC`). Loaders: window `0xD2658` (view `osk`), full keyboard `0xCCF1C`, keypad `0xCD078`.

A box gets its title through widget method `0x120`. We open the window if there is a title, and otherwise put the panel at the box (`0x377BD4`, `0x2FD8C`). That rule is our reading: `user_plugin` and `npsignin_plugin` both set titles, and a picture of a real console confirms the window for the user name only.

In code: `src/vsh/keyboard.cpp` loads the modules when `PhEditBox::BeginEdit` asks for them. A PC's keyboard works at the same time.

## Window (`osk_plugin`)

- 936×502 in the middle of the screen (`0x22EA0`, `0x22EA4`), page `phonekey8`.
- Behind it the screen is dimmed: opacity 0.7, over 1000 ms (`0x22F94`), blends 9 and 1.
- It rises 10 pixels over 150 ms (`0x55D8`, `0x52D8`) and closes over 150 ms.
- The end of the text has the mark U+25C1 (style `0x49`, vsh.elf `0x392AB4`).
- The box behind it keeps its old text until the new one is accepted.

## Keys (`oskfullkeypanel_plugin`)

Tables: keys `0x43E60`, focus `0x41C80`, symbols `0x443B0` and `0x443B4`, buttons of the controller `0x317C8`. An English system offers English, accents, 123 and URL (`0x1A000002`, vsh.elf `0x409304`).

- Keys are at half opacity unless focused (`0x420F8`). Focus images (`0x1D320`): normal 80×68, wide 165×66, copy and paste 119×65.
- Moving (`0x26AF8`): the wide keys of the last rows cover two columns, and leaving one goes back to the column the focus came from. A held button stops at the edges. With 123, going up from the last wide key lands on an empty key on the console; ours stays on the nearest key with a character.
- Input Mode menu (`0x277B4`): 200×160 at (432, −118), text size 23, fades over 150 ms.
- Symbols (`0x392A0`): cells of 45×45, 32 symbols, or 58 with accents.
- Holding square for a second shows the help for Delete All, and L1 then deletes everything (`0x2C2EC`).
- Options are a word at `+0xB14`: 1 no space, 2 no line break, 4 no option key, `0x40` no keypad key, `0x200` separate window, `0x400` and `0x2000` fades. Without line breaks that key is blank.

## Not done

- The phone keypad; its key is shown but does nothing.
- Choosing part of the text to copy. Copy takes all of it.
- Boxes of several lines, with Line Break and the up and down keys.
- Prediction, and languages other than English.
- Whether "Prediction" and the "0" beside it stay in 123 and URL has not been checked.
