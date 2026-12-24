# Clock and status strip

Status: static trace. Nothing here is implemented. Addresses are in `xmb_plugin.sprx.elf` unless `vsh.elf` is named.

## Layout

`page_xmb_indicator` in `xmb_plugin_normal.rco` holds the widgets. `0x4BD8` opens it straight after `page_xmb`, and `0xCB44` sets it up.

| Widget | Contents | Position within its parent |
|---|---|---|
| `indi_base` | `tex_indi_bg`, 560 × 82, resize mode 3 | (0, −74) from grid entries 12 and 13, anchor `0x12` |
| `indi_adjust` | Empty parent of everything below | (−26, 0) from grid entries 656 and 657 |
| `clock` | Text, anchor `0x32`, with a dark shadow at (4, −5) | (0, −12) |
| `message`, `chat` | 32 × 32 icons | −244 and −274 |
| `online`, with the text `online_num` | 32 × 32 icon and a number | −342 |
| `avatar`, `plus` | 32 × 32 icons | −376 and −410 |

Offsets are multiplied by layout factor 5 or 7, which are both 1 at 1080 lines.

## Update: `0xBC08`

- `online`, `online_num` and `avatar` show only when the state at `+0x58` is 3. **[I]** That means signed in to PSN.
- `chat`, `message` and `plus` each follow one flag, at `+0x40`, `+0x41` and `+0x42`.
- The strip is grid[12] − grid[656] plus 462 wide, or plus 282 if bit 0 of the flags at `+0xC` is clear. The flags start at 3. The width changes over 200 ms.
- If there is a message (`+0x48`), a `vsh::ScrollText` runs inside the strip.
- The whole `indicator` fades to 1 or 0 over the time at `+0x520` of the XMB object. It shows if the flag at `+5` is set and `vshcommon_0xB53FD739` is not 0, or if bit `0x10` of the flags is set. `0xC4C0` sets the flag at `+5` and `0xC4B0` clears it. Both are called from `0x2838`, which moves the XMB between its states.

## Clock text: `vsh.elf` `0x33F8EC`

Runs on a timer and redraws when the date, the time or a setting changes.

| Date setting (`0x7318FC`) | 12-hour | 24-hour |
|---|---|---|
| 1 | `%d/%m %I:%M %p` | `%d/%m %H:%M` |
| 0 or 2 | `%m/%d %I:%M %p` | `%m/%d %H:%M` |

`vsh::SetDateTimeDisplayType` (`0x352540`) stores the date setting and the 12 or 24-hour setting (0 is 12-hour). `paf::DateTime::Format` (`0x425D20`) writes hours without a leading zero in both, and minutes with one.

## Unresolved

- The factory defaults of the two settings, which the console keeps in its registry.
- How the text size in the resource (10, with grid entry 19) becomes pixels.
- How resize mode 3 and style `0x23` stretch `tex_indi_bg`.
- What `vshcommon_0xB53FD739` reports.
