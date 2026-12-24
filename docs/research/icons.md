# Category icons

Status: static trace of 4.93 `custom_render_plugin` and `xmb_plugin`, ported to `src/custom_render_plugin`. **[I]** marks an inference. Addresses are in `custom_render_plugin` unless another module is named.

The XMB icons are not pictures. Each is a normal map that a shader lights as a piece of glass, bending and tinting whatever is behind it.

## From category to icon

`xmb_plugin` `0x6F6C` looks up the category in the table at `0x1A0F8` and passes the number to interface 1 of `custom_render_plugin`, entry `0x10` (`0x19C84`). That stores a drawing object on the list, at widget `+0x3C`.

| List | user | sysconf | photo | music | video | tv | game | network | psn | friend |
|---|---|---|---|---|---|---|---|---|---|---|
| Icon | 1 | 2 | 3 | 4 | 5 | 35 | 6 | 7 | none | 8 |

PSN uses the bitmap `tex_psn` instead (`xmb_plugin` `0x705C`), a 128×128 GIM drawn without lighting. The names for all 70 numbers, such as `icon_user`, are at `0x9CF78`. A theme can replace an icon by name.

## Files

All are in `/dev_flash/vsh/resource/qgl`. A QRC is an archive of named files, optionally zlib-compressed as a whole (`QRCC`) and per file.

| File | Contents |
|---|---|
| `icontex.qrc`: `1n` to `70n` | 128×128 BGRA with mipmaps. R and G hold the normal, B a soft shape for the shadow, A the shape. Stored bottom row first |
| `icontex.qrc`: `dif` | 64×64 diffuse map shared by all icons |
| `icons.qrc`: `widgets/other/texenv.dds` | Environment map |
| `icons.qrc`: `widgets/other/amb.bmp` | 16×12 tint: a column per part of the day, a row per month |
| `icons.qrc`: `ICONS.mnu`, `override/*/ICONS.mnu` | Settings, as `NAME:type:value` lines |
| `icons.qrc`: `lib/icons/*.fpo`, `quad.vpo` | Compiled shaders |

## Settings by time of day

`0x11600` blends between two sets, using the table at `0x9C98C`:

| Hour | 0 to 1 | 5 to 7 | 11 to 13 | 17 to 19 | 23 to 24 |
|---|---|---|---|---|---|
| Set | night | yoake (dawn) | day | higure (dusk) | night |

Between those hours it blends from one to the next, with a weight that is linear in time. `0x39D6C` in `qgl_base` turns that weight into a smoothstep before it mixes the two sets. The sets differ only in light direction, tint strength and `GLASS`.

The tint is `amb.bmp` sampled at the time of day and at (month + fraction of month) / 12 + 1/24 (`0x10900`, `0x449B4`), with wrapping. This is where the monthly colour enters the icons: January is silver, December red.

This applies while the default theme's wave is visible (flag `0xA03AE`). With a custom theme the console uses the night set, no tint colour and no brightness curve (`0x14578`). We always assume the default theme.

## Drawing

`0x40CE8` draws every queued icon as a unit square, scaled to 1.05 × the widget's size (`0x91E5C`). The sizes are in [widgets.md](widgets.md).

| Shader input | Value |
|---|---|
| `PackedLightParams` | Transposed on upload. x: `ATTN DIFF`, `SPEC1`, `SPEC2`, `ENV`. y and z: the two light directions, then their powers |
| `ChangingColor` | Tint colour, `TIME COLOR MIX` |
| `Ambiant` | `AMB` colour, icon opacity |
| `ParallaxAndGlow` | `EXPOSE`, its inverse, `PAR BIAS`, `PAR SCL` |
| `Eye` | Camera position seen from the icon (`vsh.elf` `0x40754` returns the inverse matrix), less 400 in x; w is the size |
| `EnvRot` | cos and sin of an angle that turns once every 700 frames, brightness and its inverse |
| `ShadowParams` | `SHADOW STREN`, `X`, `Y` |
| `RefractParams` | `REFR` R, G and B × `REFR SCL`, then `REFR TWEAK` |
| `LuminanceParams` | A parabola through three fixed points whose heights `GLASS` scales |

A light's direction is (sin Z cos X, sin Z sin X, cos Z) for its `ANG Z` and `ANG X`. The PAF camera sits 2.5 screen heights back (`vsh.elf` `0x3A2270`), set by the `PhCamera` constructor through `0x3A2C30` and `0x371BE0`.

The shader depends on output height. Above 720 lines it is `icons_no_ss`; at 720 and below it is `icons_full_ss`, with a mipmap bias of −0.4, or −0.8 at 576 and below.

`BackgroundMap` holds the 128×128 pixels around the icon's centre, copied just before that icon draws (`0x6FD80`, called from `0x40CE8`), so it includes icons drawn earlier. The `REFR BLUR` setting only limits the mipmap level. The copy has one level, so nothing is blurred. For outputs above 1080 lines we copy a proportionally larger square.

## Verification

`icon.frag` was compared with the original microcode, run in an interpreter on the same inputs over a coloured background. For seven icons no pixel differed by more than 1.1 levels out of 255. This checks the shader, not the inputs in the table above, which come from the static trace. The result has been judged by eye against a PS3, with no visible difference; it has not been measured.

## Not done

- `icons_full_ss` for 720 lines and below. Only its mipmap bias is ported. It averages the same shading over five samples: the centre × 1/2 and four around it × 1/8, placed by `MULTI SAMP` and `MULTI ROT`.
- Theme icons.
- The lights can also be rotated by an animated value at renderer `+0x2A0`. It starts as no rotation; what changes it has not been traced.
