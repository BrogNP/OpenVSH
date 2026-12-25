# Settings submenus

How a row of Settings opens its submenu, traced through Sound Settings, whose Key Tone and Audio Multi-Output rows can be changed. Addresses name their module; `sysconf` is `sysconf_plugin.sprx`.

## Choosing a row

`category_setting_plugin` `0x56A4`:

1. Ends the glow on the row (`BlinkEnd`).
2. Plays `snd_category_decide` from `system_plugin`.
3. Asks `xmb_plugin` (interface `XMM0`, table `0x1A950`, entry `+8`) whether the row's plugin is loaded. If it is not, entry `+0x10` loads it and calls back.
4. `0x4100` then calls the first function of the plugin's interface 1 with the row's argument.

The first two words of each entry in the table at `0x8F40` are the plugin and that argument. `xmb_plugin` holds the paths of every plugin (`0x1ADE0` on). Plugin 5 is `sysconf_plugin`, 6 `netconf_plugin`, 7 `software_update_plugin` and 8 `edy_plugin`.

| Argument | Page in `sysconf_plugin.rco` | | Argument | Page |
|---|---|---|---|---|
| 0 | `page_bdvd_config` | | 8 | `page_display_config` |
| 1 | `page_music_config` | | 9 | `page_sound_config` |
| 2 | `page_chat_config` | | `0xA` | `page_security_config` |
| 3 | `page_console_config` | | `0xB` | `page_network_config` |
| 4, `0xF` | `page_xmb_menu` | | `0xC` | `page_remote_config` |
| 5 | `page_theme_config` | | `0xD` | `page_print_config` |
| 6 | `page_date_time_config` | | `0xE` | `page_game_config` |
| 7 | `page_device_config` | | | |

## Opening and closing

`sysconf` `0xCEA88` opens a page, whose `OnInitMain` event reaches `0xCF228`. That sets the XMB's depth to 1 and opens the page from the table above.

Cancel (`0xC4318`) plays `snd_cancel`, remembers the row in `category_setting_plugin`, and calls `0xCF048`, which unloads the plugin and sends the XMB commands 2 and `0x12`.

## The state of the XMB

`xmb_plugin` keeps one word at `+0x524`. `0x2838` (value, mask) changes it and animates the bar:

| Bits | Meaning |
|---|---|
| `0x00F` | Depth of submenus |
| `0x030` | An option menu is open |
| `0x1C0` | Shown (`0x40`), hidden (0), and other fades |
| `0xE00` | Something else takes the place of the XMB while its bar stays: `0x400` a question about the focused row, `0x200` and `0x800` not used here |
| `0x1000` | Fades in over 500 ms and out over 380 ms |

Showing and hiding has two speeds. The bar itself fades out over 2000 ms, but the category icons (`SetTopAlpha`) and the rows are gone after 300 ms. With `0x1000` in the mask, for logging in, it all takes 380 ms, and 500 ms to return. `0x400` has no fade of the bar: icons and rows go in 200 ms, except the icon of the focused row, which moves by `grid[0x1EE]`, `grid[0x1EF]` (75, -35) and loses its texts. `xmb_plugin` `0x2838`, and `explore_plugin` `0x6A528` for `0xE00` and `0x6B6A8` for `0x1C0`.

For depths above 1, *d* is the depth plus 0.5. For 1 it is 1. Everything below takes 200 ms (`+0x520`, from `0x17FBC`) on curve 5. Moves go through vtable entry `+0x140`, which slides a widget to a position given with layout ids. Numbers are for 1080 lines.

| What | Goes to | At depth 1 |
|---|---|---|
| The bar | x = `factor[0x16]` × *d* + `grid[0x101]` | -657, from -395 |
| Other lists | x = `factor[10]` × (index + 1.1 × *d*) ± the usual gap | 220 further right |
| | y = `factor[0x1A]` × *d* | 7 |
| | z = `factor[0x16]` × 0.6 × *d* | -157.2 |
| Icons of the other lists | opacity 0 (`SetTopAlpha`) | |
| The name of the category | opacity 0 (`SetTopLabelAlpha`) | |
| Texts of the selected list's rows | opacity 0 (`HideLabel`) | |

A category can replace the layout id of the bar's x through its `CAT0` entry `+0x48`. Settings does not change it.

Categories hear of this through `CAT0`: `+0x58` before the first submenu opens, `+0x5C` after the last closes, and `+0x44` each time, with the duration, the state and the mask. Settings (table `0x8E24`) uses them as follows:

- `+0x58` (`0x47A8`) removes the rows' texts at once. `+0x5C` (`0x702C`) puts them back, and they then fade in.
- `+0x44` (`0x6908`), for a depth of *D*: the focused row goes to opacity 0.8 - 0.1 × *D*, and the others to 0.25 / *D*. The others also move to x = -0.47 × *D* and z = 0.6 × *D*, in units of `factor[0x16]`: 123.1 and -157.2. Their y stays. At depth 0 everything returns to its place and the title glows again.

The camera sits 2700 (2.5 × 1080) from the plane z = 0. Something at z is drawn 2700 / (2700 - z) times its size, moved towards the centre of the screen by the same factor.

## A submenu page

The resource names an event for each thing that can happen, and the table at `sysconf` `0x1545C4` connects them to code. For Sound Settings:

| Event | Code | Does |
|---|---|---|
| `OnInitMenuSoundConfig` | `0xC16A4` | Makes the rows |
| `OnInitXmListSoundConfig` | `0xBFA28` | Sets up the list, on the row remembered |
| `OnScrollInXmListSoundConfig` | `0xC51A4` | Fills in a row that comes into range |
| `OnActivateMenuSoundConfig` | `0xC154C` | Starts the glow |
| `OnCursorMoveXmListSoundConfig` | `0xC5DD8` | Changes the explanation, and calls entry `+8` of `custom_render_plugin`'s interface |
| `OnPushXmListSoundConfig` | `0xC4D8C` | Opens the row's options |
| `OnCancelMenuSoundConfig` | `0xC4318` | Closes the submenu |
| `OnInitMlistSoundConfig` | `0xC59A4` | Selects the present value in the options |
| `OnPushMlistSoundConfig` | `0xC5A78` | Plays `snd_decide` and stores the choice |
| `OnCancelPageSoundConfig` | `0xC4508` | Plays `snd_cancel` and closes the options |

A row is a number, a title, the page with its options, and an explanation. Its value is the text of the chosen item on the options page, read from the resource (`0xCE1D4`).

### The list

`0xCE5C4` sets up every submenu's list. Its position is not in the resource: it is `grid[0x101]`, `grid[0x102]`, `grid[0x103]` (-395, 35, 0 at 1080 lines). Rows use type 2 of `SetItemType`:

| | Id | At 1080 lines |
|---|---|---|
| Distance between rows | `grid[0x69]` | 80 |
| Extra gap above the focused row | `grid[0x75]` | 95 |
| Extra gap below it | `grid[0x81]` | 95 |
| Rows kept above | `grid[0x90]` | 6 |
| Rows kept below | `grid[0x94]` | 6 |

The rows start hidden and input is locked. Every 16 ms, `0xCD6B0` checks whether the icons have loaded; then the rows fade in over 200 ms and input returns.

It also adds a plane with `tex_arrow_xmb`, `grid[0x18A]` × `grid[0x18B]` (30 × 30). Its position is its right edge. It fades in over 100 ms while it slides from x = 0 to 0.4 × `factor[0x16]` (-104.8) from the list, over 120 ms. The image has 14 frames from top to bottom, each shown for 100 ms.

`0xCE300` fills in a row: icon `0x17` of `custom_render_plugin` at `grid[0x41D]` × `grid[0x41E]` (81 × 81), the title as text 4 and the value as text 6. `vsh.elf` `0x3FADEC` lays out rows of type 2:

| | x | y | Size |
|---|---|---|---|
| Title | `grid[0x1A]` = 60 | `grid[0x59]` = 5 | `grid[0x12]` = 32 |
| Value | `grid[0x5B]` = 735 | 0 | `grid[0x16]` = 19 |

Unfocused rows have their icon at 0.42 of its size and their texts at 0.45 opacity, as in the categories. A title of 663 pixels or more (`grid[0x5B]` - `grid[0x1A]` - `grid[0x4AE]`) hides the value.

### The explanation

`0xA7E30` gives the focused row a text of its own, and `0xA89C8` removes it from the row before. It starts at the row's x = 60 and y = -18 (`-grid[0x4F]`), from its top left, with size `grid[0x16]` = 19, width `grid[0x3E]` = 1189 and 3 pixels between lines.

### Sound Settings

| Row | Title | Options |
|---|---|---|
| 0 | `msg_sound_output_setting` | A wizard |
| 1 | `msg_audio_multi_output` | `page_sound_config_multi_output` |
| 2 | `msg_sound_key` | `page_sound_config_operation_sound`: off, on |

Choosing a value for `msg_sound_key` (`0xC1404`) calls `Sound::Output::Enable`, then saves it through `xSettingSystemInfoGetInterface`, entry `+0x60`; entry `+0x64` reads it. This is the switch for menu sounds.

The values come from the registry; see [registry.md](registry.md). A choice is saved at once.

Audio Multi-Output is saved but does not change the output yet. On the console it also starts a dialog that chooses the connectors (`0xC184C`, `0xC5A78`), which is not built. Neither is the wizard of the first row.

### Theme Settings

Argument 5. The list is `xlist_theme_config`, and its row is remembered in slot 7. `0xB99C` makes the rows. They show the settings of the user who is logged in:

| Row | Title | Setting | Value shown |
|---|---|---|---|
| 0 | `msg_theme` | | `msg_theme_default` |
| 1 | `msg_color` | `0x5F` | `msg_theme_default` for 0, nothing for a colour (`0x12664`) |
| 2 | `msg_background` | `0x5A` | `msg_theme_default`, `msg_theme_classic`, `msg_wallpaper` |
| 3 | `msg_font` | `0x5B` | `msg_theme_default`, or `msg_font_01` for 3 and `msg_font_02` for 4 |

Only the colour can be changed so far. `0x11F50` opens `page_optionmenu` for it, at `grid[0x47B]`, and uses `plane_menu0_center`. That page holds planes for several menus without rows, which code fills in; its events are called `Menu::cb…`.

- There are 13 rows: `msg_theme_default`, then the character U+25A0 twelve times, each in a colour of its own and at size `grid[0x468]` (31).
- The panel opens on the saved colour. Once the cursor has rested for 500 ms on a row, the background shows its colour (timer `0x18`).
- Cross (`0x135E0`) plays `snd_decide`, shows the colour and saves it. Circle (`0x12474`) plays `snd_cancel` and goes back to the saved one.

`custom_render_plugin` gets the number as event 0, sub-event 6 (`0x15B54`), and keeps it at `0xA03B8`. 0 follows the clock. For 1 to 12, `0x11C58` takes noon on the first of that month instead of the time, for the backdrop, the wave, the icons and the system colour. The change takes 1 second. During the cold boot and the first 5 seconds nothing happens, and the first tick of the clock after that applies it.

## The side panel

Options open in `vsh::OptionMenu`, from `vshcommon` in `vsh.elf` (`0x345000` to `0x34A400`). Ported in `src/vsh/option_menu.cpp`. Numbers are for 1080 lines.

| Part | Size | Drawn |
|---|---|---|
| `tex_optionmenu_line` | `grid[0x4BC]` × `grid[0x4BD]` (4 × 1080) | As it is |
| `tex_optionmenu_bg` | `grid[0x4BE]` × `grid[0x4BF]` (536 × 1080) | Tinted with the system colour |
| `tex_optionmenu_base` | `grid[0x4BA]` × `grid[0x4BB]` | Black and subtracted, so it changes nothing. Ours skips it |

The panel's x is `grid[0x454]` - `grid[0x4B6]` = 300, from its left edge.

| | Starts | z | Opacity |
|---|---|---|---|
| Opening | 33.3 ms after the page (`0x68CE0C`), with `snd_option` | `grid[0x4B9]` = 384 to 0, 300 ms, curve 5 | 0 to 1, 300 ms, curve 3 |
| Closing | At once | 0 to 384, 300 ms, curve 4 | 1 to 0, 300 ms, curve 4 |

The page below gets the focus back as soon as closing starts. The panel's page is closed after 310 ms, and until then the panel counts as open (`0x346CB4`).

The list inside is a `PhMenuList`: see [widgets.md](widgets.md). `sysconf` `0xCEDD8` places it at `grid[0x367]`, `grid[0x368]` (15, -7), not at the position in the resource.

While the panel is open, `sysconf` `0xCD31C` dims the list behind it over 200 ms: values and the other titles to 0, and the other icons to 0.5. The focused title and the explanation go to 0.4 at once. `0xCDC40` and `0xA8D34` undo this.

In our code, a settings page opens its panel with `OpenOptions` and closes it with `CloseOptions` (`src/sysconf_plugin/setting_page.cpp`).

### The system colour

`basic_plugins` keeps the colour (`0x4FDFC`, at first 0.32, 0.36, 0.37), and `custom_render_plugin` `0x10900` sets it. It takes a colour for the time of year from a table of 12 (`0x91AA0`), interpolated through the month, and mixes it with (0.30, 0.30, 0.32) by a share for each hour (`0x91B30`). Ported in `src/custom_render_plugin/system_colour.cpp`.

When the colour changes, an open panel fades to it over 1000 ms on curve 3 (`0x346D84`).

Not done: the colour used while music plays.

## Still to trace

- `vsh::ScrollText`, which moves titles that are too long.
- Whether the sparkles take an icon's depth into account (`custom_render_plugin` `0x2F90C`). Ours ignore it.
- The upper menu and deeper levels of `vsh::OptionMenu`.
