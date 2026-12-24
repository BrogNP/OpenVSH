# Clock and status strip

Status: static trace of 4.93, ported except where noted. Values are at 1080 lines. The strip is in `src/xmb_plugin/indicator.cpp`, its text in `src/vsh/date_time.cpp` and the round clock in `src/basic_plugins/busy.cpp`.

## The strip

Addresses are in `xmb_plugin.sprx`. `0x4BD8` opens `page_xmb_indicator` of `xmb_plugin_normal.rco` straight after `page_xmb`, with priority `0x17`, and `0xCB44` sets it up.

| Widget | Contents | Position within its parent |
|---|---|---|
| `indi_base` | `tex_indi_bg`, cut into nine parts | Right, top edge at (960, 466) |
| `indi_adjust` | Empty parent of everything below | (804, 436) |
| `clock` | White text, size 26 (`grid[0x13]`) | Right, baseline at (0, −12) |
| `message`, `chat` | 32 × 32 icons | x = −244 and −274 |
| `online`, with the text `online_num` | 32 × 32 icon and a number | x = −342 |
| `avatar`, `plus` | 32 × 32 icons | x = −376 and −410 |

- The clock's shadow is at (4, −4), which `0xCB44` sets over the resource's (4, −5). It is subtracted, in the resource's grey of 0.25.
- `indi_base` starts at the authored 560 × 82. Each update sends it over 200 ms, with curve 5, to a width of `grid[0xC]` − `grid[0x290]` + 462 = 592, or 180 less if bit 0 of the flags at `+0xC` is clear. The flags start at 3.
- Its height is 60, or 88 while there is a message (bit 1 of the flags). Where layout factor 5 is under 0.5, the 88 is 82.

The update at `0xBC08` also does this:

- `online`, `online_num` and `avatar` show only when the state at `+0x58` is 3. **[I]** That means signed in to PSN.
- `chat`, `message` and `plus` each follow one flag, at `+0x40`, `+0x41` and `+0x42`.
- A message (`+0x48`) runs through the strip as a `vsh::ScrollText`.
- `indicator` fades to 1 or 0 over the time at `+0x520` of the XMB object (200 ms), in a straight line. The same flag goes to entry `0x50` of `system_plugin`, below.

`0x2838` shows the strip (`0xC4C0`) when the XMB's state has any of the bits `0x1C0` and none of `0x30`, and hides it otherwise (`0xC4B0`). So it stays in submenus and beside the settings' side panel, and goes under the XMB's own option menu. `vshcommon_0xB53FD739` can also hide it: it returns whether a count of requests to hide it is 0.

Not done: the icons and messages, which all need the network.

## The text: `vsh.elf` `0x33F8EC`

Runs every 1000 ms (timer `0x64`) and redraws when the date, the time or a setting changes.

| Date setting | 12-hour | 24-hour |
|---|---|---|
| 1 | `%d/%m %I:%M %p` | `%d/%m %H:%M` |
| 0 or 2 | `%m/%d %I:%M %p` | `%m/%d %H:%M` |

`paf::DateTime::Format` (`0x425D20`) gives only minutes a leading zero. `%p` is AM or PM.

The settings are `/setting/dateTime/dateFormat` (`0x9A`) and `timeFormat` (`0x9B`, 0 for 12-hour). A US console starts with 2 and 0. If they cannot be read, the shell uses 0 and 1.

## The round clock: `system_plugin`

Addresses are in `basic_plugins.sprx`. `0x44A8` opens `page_busy` with priority `0x14`, so it lies over the strip. All images are DXT5.

| Widget | Image | |
|---|---|---|
| `busy_icon_shadow` | `tex_busy_shadow` | Subtracted (blend `0xB`) |
| `busy_icon_anim1` | `tex_busy` | Only while busy |
| `busy_icon` | `tex_busy` | At (830, 436), 36 × 36 |
| `busy_short`, `busy_long` | `tex_busy_s`, `tex_busy_l` | The hands, 8 × 36, turning about their centre |

Entry `0x50` of interface 1 (`0x3824`) shows or hides it. Entries `0x44` and `0x48` add to and take from a count of things that are busy. `0x3584` then fades the parts over 100 ms.

`0x3454` sets the hands at once and every 1000 ms (timer `0x1F4`). `0x3354` turns each to its place over 750 ms with curve 5, always clockwise. The long hand counts seconds of the hour and the short one seconds of the half day, so both move steadily.

Not done: the busy state, in which `0x77A4` spins the hands and `busy_icon_anim1` grows and fades.
