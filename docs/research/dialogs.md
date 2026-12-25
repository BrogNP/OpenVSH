# Message dialogs

Traced in 4.93. `vsh::MessageDialog` is in `vsh.elf` (`0x381000` to `0x38A000`). Plugins open one with `vshcommon_0x33C12393`. Ported in `src/vsh/message_dialog.cpp`.

## Layout

The parts are made in `0x386100`, styled in `0x3866FC` and `0x385CAC`, and placed in `0x386D24`. Argument 5 picks the table. Numbers are for 1080 lines.

| | Kinds 0, 1, 4, 7, 10 | Kind 2 |
|---|---|---|
| Table | `0x6FA9AC`, `0x6FB0B0` | `0x6FAA0C` |
| Used for | Most messages | A question beside an icon, such as changing the user |
| Position | (0, 0) | `grid[0xAC]`, `grid[0xAD]` (320, 0) |
| Width of the text | `grid[0x9C]` (1280) | `grid[0xAE]` (800) |
| Greatest height of the text | `grid[0x9D]` (261) | `grid[0xAF]` (600) |
| Behind it | Type 0: `tex_msgdialog_bg` and `tex_msgdialog_bg2` | Type 1: nothing |

Shared: text size `grid[0x14]` (23), 11 between lines (`grid[0xA0]`), 50 above the buttons (`grid[0x9E]`), 120 between them (`grid[0x9F]`).

The text and the buttons are one block in the middle, as tall as the text needs. The height in the table is a limit, above which the text scrolls. The two lines are at ±340 (`grid[0xBD]`) and always cross the whole screen, wherever the text is.

With type 1, the screen is not dimmed. What is behind the question goes away instead: see state `0x400` in [settings.md](settings.md).

## Timing

After 16 ms, the back appears over 350 ms, the lines over 500 ms and the text over 250 ms (`0x387BA4`). Closing takes 200 ms (`0x382D9C`).

## Not done

- Scrolling a text that is too tall.
- The other kinds, and dialogs with progress or input.
