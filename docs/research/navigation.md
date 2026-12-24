# Navigation: from button press to movement

Status: static trace of 4.93 `vsh.elf`, `/PS3_OS/02_VSH/Executable/vsh.elf` in Ghidra. Not checked on a running system. **[I]** marks an inference. Names such as `PafUpdateInput` are ours; names with `Ph` or `paf::` mostly come from the binary's own symbols.

## Frame order

`PafUpdateInput` (`0x4280D4`) runs before `PafUpdateAndDraw` (`0x38A3B8`), both inside the second of the three PAF frame calls (`0x356F94`). Within the update, events are dispatched before widget timers advance, so a press moves the selection in the frame that reads it.

## Buttons to key events

`PafPostPadKeycodes` (`0x428DE8`) compares the held buttons with the previous frame. Each frame it posts one of these, in order of preference:

1. every release (event `0x12`),
2. one new press (event `0x11`),
3. one repeat (event `0x11` with the repeat flag).

| Setting | Default | Address |
|---|---|---|
| Delay before the first repeat | 296 ms | `0x6FD87C` |
| Interval between repeats | 46 ms | `0x6FD880` |

The delay timer starts at −1 and counts down, so the first repeat needs 295 ms. Timers reset to 0 after a repeat and do not carry over the excess. The button table is at `0x6FD63C`; Circle is keycode `0x1B` (decide) and Cross `0x1C` (cancel) before the system's enter-button setting is applied.

## Gamepads

`0x444190` reads seven gamepads. Ported in `src/paf/pad.cpp`.

The left stick stands in for the directional buttons:

1. Each axis runs from −128 to 127. Within a radius of 37 (`0x6FDA60`) it counts as centred; the rest is stretched over the whole range.
2. An axis counts as a direction from 70 (`0x6FDA5C`) and stops below 66 (`0x6FDA58`).
3. If any direction from the last frame is still held, last frame's directions stay as they were. Otherwise up and down win over left and right, unless both come from the stick.

One gamepad is in use at a time: the first with anything held, until another has a new press or its stick moves by more than √24 in a frame. The function that calls `0x444190` does this.

On Windows, Xbox gamepads come from XInput and Sony's (DualShock 4, DualSense) from their raw reports, in `src/platform/win32/gamepad.cpp`.

## Left and right: `PhXmBar`

The `xmenu` widget in `xmb_plugin_normal.rco` is a `PhXmBar`. Its key handler is `0x3AF01C`.

- A move takes a nominal **200 ms** with **curve 5**, at any repeat speed.
- The bar moves to x = −(new category × `factor[10]`). Lists before the current one sit a further `factor[11]` to the left, and lists after it a further `factor[12]` to the right. See [widgets.md](widgets.md).
- The old list loses focus and hides its items, and the new one gains focus and shows them, over the same time.
- It then raises `onCursorMove` (`0x80005`). Event offsets `0x0C`/`0x10` are the new category and item, and `0x14`/`0x18` the old ones.

`ScrollRight` is `0x3AD3BC` and `ScrollLeft` is `0x3AD728`.

## Up and down: `PhXmList`

The key handler is `0x3B6E7C`. The first press takes 200 ms. While the button is held, a counter *n* speeds the list up:

- step = n / 10 + 1 (integer division)
- duration = 1420 / ((n mod 10) × 0.1 + step + 3.75) ms
- repeat interval = 0.3 × duration, used only below 64 ms and never less than 18 ms
- *n* grows by step on each repeat, up to `0x1067`
- once step passes 60, the list also skips extra items without animating them

Releasing the button resets the counter and the interval. Focus changes on items always take 200 ms.

## Timers and curves

`paf::PhTimer` counts in frames. `PafUpdateElapsedFrames` (`0x372158`) averages the last six frame times, caps each at 0.1 s, and snaps values close to a whole number. The nominal frame is 16.67 ms, 20 ms or 41.67 ms depending on the display mode (`0x3729A8`).

| Curve | Progress |
|---|---|
| 0 | t |
| 1 | √t |
| 2 | t² |
| 3 | (sin((t − ½)π) + 1) / 2 |
| 4, 5 | Each frame, p += (1 − p) × k |

For curve 5, with *n* the duration in frames: k = 0.9615, 0.78125, 0.6369, 0.5291 for n = 1 to 4, and 1 / ((n − 5) × 0.3333 + 2.2) from n = 5. Curve 4 has its own table and formula at `0x68EB1C`.

*n* is truncated, so 200 ms at 60 Hz gives 11 frames rather than 12, and k = 0.238. The move is about 95% complete after those 11 frames and settles over roughly 35 more. The duration therefore sets the speed, not the end time.

## Spacing tables

`/dev_flash/vsh/etc` holds `layout_grid_table_*.txt` (4602 numbers) and `layout_factor_table_*.txt` (143 numbers) for 272, 480, 720 and 1080 lines. `0xBC0F8` loads all four pairs, and `vsh::LayoutTable::Swap` picks one by display mode.

| | 1080 | 720 | 480 | 272 |
|---|---|---|---|---|
| `factor[10]`, category spacing | 200 | 135 | 80 | 80 |
| `factor[11]`, extra gap on the left | 10 | 7 | 4 | 4 |

The 272 grid file has a blank line at entry 2584. The firmware's reader stops there and ignores the error, leaving the rest uninitialised. OpenVSH uses zero for those entries.

## Not read yet

- How the starting category is chosen (`0x6A8C` in `xmb_plugin`).
- What each remaining table entry means.
- The analogue stick and keyboard paths, beyond their repeat settings.
