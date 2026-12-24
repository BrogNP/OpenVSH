# RCO widgets and XMB layout

Status: static trace of 4.93 `vsh.elf`. All offsets are into the node's data, after its 0x28-byte header.

`PafBuildRcoWidget` (`0x35F82C`) turns RCO object nodes into widgets.

## Shared attributes

Every widget node starts with these 0x58 bytes (`0x35F280`). All 5,485 widget nodes in the firmware fit this layout.

| Offset | Type | Meaning |
|---|---|---|
| `0x00` | 3 floats | Position |
| `0x0C` | 4 floats | Colour, RGBA |
| `0x1C` | 3 floats | Size |
| `0x28` | 3 floats | Scale |
| `0x34` | u16 | Style `0x12`, the anchor (`0x36D90C`), below |
| `0x38` | reference | `onInit` event |
| `0x40` | 3 u32 | Layout ids for the position |
| `0x4C` | 3 u32 | Layout ids for the size |

The anchor shifts the widget by half its size: bits 1 and 2 to + and − x, `0x20` and `0x10` to + and − y, `0x200` and `0x100` to + and − z.

## Layout ids

`0x33FC30` resolves each component as

> value = `factor[id >> 16]` × authored + `grid[id & 0xFFFF]`

`factor[0]` is 1 and `factor[1]` is 0, so an id of `0x0001xxxx` means "use the table only". The origin is the centre of the screen and y points up.

`xmenu` is authored at (−395, 40) with ids `0x10101` and `0x10102`. At 1080 lines that gives (−395, 35).

## Category bar: `xmenu`

| Offset | Meaning |
|---|---|
| `0x58` | Number of lists |
| `0x5C`, `0x64`, `0x6C`, `0x74`, `0x7C` | `onPush`, `onContextMenu`, `onCursorMove`, `onScrollIn`, `onScrollOut` |

Its children are `xlist` nodes: item count at `0x00`, a texture at `0x04` and a text at `0x0C`.

With category *c* selected and spacing *s* = `factor[10]`:

- the bar's origin is at x = −*c* × *s*
- list *i* is at *i* × *s* from the origin, less `factor[11]` if it is before *c*, plus `factor[12]` if it is after

The selected list and the others are drawn differently (values at 1080 lines):

| | Selected | Others | Traced from |
|---|---|---|---|
| Icon y | 225, `grid[0x97]` | 215, `grid[0x98]` | |
| Icon size | 159.36 | 111.55 | 166 (`grid[0x8C]`, `grid[0x8D]`) × 0.96, others × 0.7 again: `0x3ED310`, `0x68FBD4`, `0x68FBD8` |
| Opacity | 1 | 0.7 | `0x3EE1D8`, `0x68FC10` |
| Name | shown | hidden | |

`FocusIn` (`0x3B0D90`) and `FocusOut` (`0x3B4484`) animate between the two over 200 ms with curve 5. `0x3ADB30` jumps without animating. Opacity is rounded to a byte (`0x36EE64`).

The name (`0x3EDEC4`) is white with no shadow, size `grid[0x15]` (21). It is centred with its baseline at y = `grid[0x99]` (146). Anything below 0.03 opacity is not drawn. See [text.md](text.md).

## Which categories appear

`xmb_plugin` removes the TV category (`0x9320`) unless the conditions at `0x89EC`, `0x8120` and `0x8210` hold, which leaves nine. The bar starts on Users (`0x603C`). Later loads restore the last category, saved at `0x64F8`; we do not do that yet.

## Items in a list

Not implemented yet. For the default list type (`0x3B2E04`):

- row pitch `grid[0x67]`
- extra gap above the focused row `grid[0x73]`, and below it `grid[0x7F]`
- four rows above the focus (`grid[0x8E]`) and six below (`grid[0x92]`)

The focused row stays at y = 0. Rows are recycled as the list scrolls.

## Category icons

Drawn by `custom_render_plugin`: see [icons.md](icons.md).
