# RCO widgets and XMB layout

Status: static trace of 4.93 `vsh.elf`. **[I]** marks an inference. All offsets are into the node's data, after its 0x28-byte header.

`PafBuildRcoWidget` (`0x35F82C`) turns RCO object nodes into widgets.

## Shared attributes

Every widget node starts with these 0x58 bytes (`0x35F280`). All 5,485 widget nodes in the firmware fit this layout.

| Offset | Type | Meaning |
|---|---|---|
| `0x00` | 3 floats | Position |
| `0x0C` | 4 floats | Colour, RGBA |
| `0x1C` | 3 floats | Size |
| `0x28` | 3 floats | Scale |
| `0x34` | u16 | Style `0x12`, the anchor **[I]** |
| `0x38` | reference | `onInit` event |
| `0x40` | 3 u32 | Layout ids for the position |
| `0x4C` | 3 u32 | Layout ids for the size |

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

A list draws its icon at y = `grid[0x97]` (225 at 1080), sized `grid[0x8C]` × `grid[0x8D]` (166 × 166), and its label at y = `grid[0x99]` (146). Another state uses `grid[0x98]` for the icon.

## Items in a list

Not implemented yet. For the default list type (`0x3B2E04`):

- row pitch `grid[0x67]`
- extra gap above the focused row `grid[0x73]`, and below it `grid[0x7F]`
- four rows above the focus (`grid[0x8E]`) and six below (`grid[0x92]`)

The focused row stays at y = 0. Rows are recycled as the list scrolls.

## Category icons

Only the PSN icon is a bitmap in `xmb_plugin_normal.rco`. `custom_render_plugin` names the others (`icon_user`, `icon_photo` and so on) and loads `/dev_flash/vsh/resource/qgl/icontex.qrc`. `icons.qrc`, which `qglbase` names, holds settings for refraction, lighting and shadow, with separate sets for day, night, boot and music, plus compiled shaders. **[I]** The default icons are therefore lit, refractive surfaces drawn from those textures. The drawing code has not been traced.

## Next step

Trace how `custom_render_plugin` draws an icon, then port it. That needs a shader compiler in the build and a decoder for the textures in `icontex.qrc`.
