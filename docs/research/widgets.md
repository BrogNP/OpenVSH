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

## Pages

`PageOpen` (`0x364CE8`) takes a priority. All open pages of all views are in one list (`0x3577E4`), and a **lower** number lies on top. Pages with the same number go by their place in the resource. −1 takes the view's own number, from `+0x68` of its parameters (`0x365DCC`), which is 100 unless the loader sets it.

| Priority | Pages |
|---|---|
| 100 | `system_plugin`, `custom_render_plugin` and `msgdialog_plugin` by default |
| `0x62` | `software_update_plugin` |
| `0x32` | `xmb_plugin` and `netconf_plugin`, so the category bar |
| `0x31` | `sysconf_plugin`, so the settings and their side panel |
| `0x17` | `page_xmb_indicator` |
| `0x14` | `page_busy` |
| 10 | `page_coldboot` |
| 7 | `impose_plugin` |

## Planes and texts

A plane (`0x802`) has a reference to its image at `0x58`: kind `0x402`, then where the texture's node is in the file. The number at `0x60` cuts the image in three across (1), or across and down (3). `PhSPrimDiv` (`0x36FF38`) then keeps the outer parts at a third of the image, times style `0x23`, and stretches the middle. Images fainter than 0.03 are not drawn (`0x36F2B8`).

A text (`0x80D`) has a reference to its words at `0x58`, its shadow's colour at `0xAC` and the layout id of its size at `0xDC`. The size written beside it does not count (`0x38E750`).

An animation's step `0x906` fades a widget: a reference to it, the time, the curve and the opacity.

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

## Rows in a list

A category's list is a `PhXmList` (constructor `0x3B6B64`), and each row a `PhXmItem` (init `0x3FD29C`, layout `0x3F85BC`, animation targets `0x400DA8`). Ported in `src/paf/xm_list.cpp`. What the rows contain is in [explore.md](explore.md).

`SetItemType` (`0x3B2E04`) chooses the spacing. Categories use type 1:

| | Type 0 | Type 1 | At 1080 lines, type 1 |
|---|---|---|---|
| Distance between rows | `grid[0x67]` | `grid[0x68]` | 80 |
| Extra gap above the focused row | `grid[0x73]` | `grid[0x74]` | 305 |
| Extra gap below it | `grid[0x7F]` | `grid[0x80]` | 95 |
| Rows kept above | `grid[0x8E]` | `grid[0x8F]` | 4 |
| Rows kept below | `grid[0x92]` | `grid[0x93]` | 6 |

The focused row stays at the list's own position. When the focus moves, only the list's origin and the two rows involved glide (`0x3AF45C`, `0x3AF6A8`); the resting places of the others do not change. A row that comes into range is made at its resting place, unfocused.

| | Focused | Others |
|---|---|---|
| Icon size | full | × 0.42 |
| Text opacity | 1 | 0.45, times styles `0x54` (title) and `0x58` (description) |

The change takes 200 ms with curve 5.

The focused row's title glows while its list has the focus (`+0x3A1`, set by `FocusIn` `0x3B0D90` and cleared by `FocusOut` `0x3B4484`), which is the selected category. The strength starts at 0.30, reaches 0.68 after 600 ms and returns, in a straight line both ways (timer `0x100000E`, callback `0x39D8B4`). `BlinkStart` (`0x3BAA64`) starts the pulse again on every move; `BlinkEnd` (`0x3BA9D4`) removes the glow at once. How it is drawn is in [text.md](text.md). A second mode, for rows with `+0x2AC` = 2, is not ported.

Text starts at the x given by style `0x69`, whatever the icon's size:

| | Size | Anchor | y | Width | Line spacing |
|---|---|---|---|---|---|
| Title | `grid[0x12]` (32) | left, middle | `grid[0x59]` (5) | `grid[0x2D]` (964), or `grid[0x3A]` (720) for class `0xC` | 1 |
| Description | `grid[0x17]` (18) | left, top | −`grid[0x4F]` (−18) | the title's | 3 |

Rows can be set all at once (`SetItemNum` `0x3B0FE4`, `Redraw` `0x3B0EEC`), or added one at a time (`InsertItem` `0x3B7644`), which moves the others aside over the given time.

`SetArrowAlpha(0)` hides the arrow in categories. Not done: titles that scroll when too long (`vsh::ScrollText`), the third text line, and the scrollbar shown during fast scrolling (explore `0x69FB0`, `0x6C278`).

## Menu lists

The list in the side panel is a `PhMenuList`. Ported in `src/paf/menu_list.cpp`. In the resource it is a node of type `0x809`, inside a plane (`0x802`), with items of type `0x80A` whose text is at `0x00`:

| Offset | Meaning |
|---|---|
| `0x58` | Visible rows |
| `0x60`, `0x64` | Position of the selected row, selected row |
| `0x68`, `0x6C` | Distance between rows, and its layout id |
| `0x70`, `0x74` | Layout ids |
| `0x38`, `0x80`, `0x88` | `onInit`, `onPush`, `onCursorMove` |

The side panel's list, at 1080 lines:

| | Id | Value |
|---|---|---|
| Distance between rows | `grid[0x4B7]` | 40 |
| Text size | `grid[0x14]` | 23 |
| Visible rows | `grid[0x37F]` | 21 |
| Selected row, once the list scrolls | `grid[0x380]` | 9 |

- With *n* visible rows, the baseline of row *i* is at ((*n* - 1) × distance - *h*) / 2 + (first - *i*) × distance, where *h* is the font's ascent × size × 0.8.
- Scrolling takes 200 ms with curve 5. The list does not wrap.
- The selected row is white (1.0) and grows to 1.06 over 100 ms with curve 5. It glows as rows in the XMB do. The others are 0.9 (`0x3DA0E0`).
- A row's shadow is at (3, -3). Once the row has been deselected it is at (4, -5). How it is drawn is in [text.md](text.md).
- Keys are handled at `0x3DB534`. Up and Down raise `0x80008`, for the sound, before the move. Deciding raises `0x80007`, for the sound, then `0x80004`. Holding the button does not decide again.

Not done: long texts that scroll, disabled rows and the scrollbar.

## Category icons

Drawn by `custom_render_plugin`: see [icons.md](icons.md).
