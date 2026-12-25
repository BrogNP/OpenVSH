# Category contents

Status: static trace of 4.93 `explore_plugin`, `category_setting_plugin` and `xmb_plugin`. Ported for a retail console that is offline and has nothing on it. How rows look and move is in [widgets.md](widgets.md).

## Which module fills which category

`xmb_plugin` loads two views for the full XMB:

| View | Module | Resource | Fills |
|---|---|---|---|
| `explore_plugin` | `explore_plugin.sprx` | `explore_plugin_full.rco` | every category except Settings |
| `category_setting_plugin` | `category_setting_plugin.sprx` | `category_setting_plugin.rco` | Settings |

Both register interface `0x43415430` (`CAT0`).

**The `explore_category_*.sprx` modules are not used here.** They hold the same code for a single category. `vsh.elf` loads three of them (user, photo and music) for dialogs that need only that one (names near `0x674120`).

Settings is the trap: `category_sysconf.xml` and `explore_category_sysconf.sprx` describe the same rows with flat images, but the full XMB never reads them.

## Explore

`0x1BFD8` loads the selected category first and then the rest, from 9 down to 0. Each one (`0x1BD4C`, factory `0x6B134`, vtable `0x27B780`) takes over the list widget that `xmenu` already has, so rows belong to the category itself. Only opened folders get lists of their own.

The table at `0x27A4AC` gives each category a list of modes and URLs. Mode 1 is the ordinary console:

| Category | URL after `xmb://localhost/%flash/xmb/` |
|---|---|
| Users | `category_user.xml#root` |
| Photo, Music, Video, TV | `category_NAME.xml#root` |
| Game | `category_game.xml#root` |
| Network, PSN, Friends | `category_NAME.xml#root` |

Files are XMBML. A view holds attributes and a list of items and queries. A query stands for the rows of another view in the file (`#name`) or of a provider (`user://`, `xcb://`, `host://`). Read by `src/xmbml/xmbml.cpp`.

As providers finish, their rows are inserted over 200 ms (`0x270994`).

### Segments

Each entry of a category's `root` view is a segment. Its rows are the entries of the view that it points to; a query there is one row, a folder. Attributes come from the table named by `attr` or else `key`.

Segments load in ascending `focus_priority` (`0x484E4`; absent means 0), but their rows appear in file order. The first row to arrive in an empty list takes the focus and keeps it as others are inserted around it, so priorities decide where each category starts. `custom_priority` only counts in load reasons 7, 8 and `0xC`, and needs bits from the network (`0x389FC`).

`sel://localhost/NAME?TARGET` stands for `TARGET` on a condition (`0x1D4588`):

| Name | Condition | Offline |
|---|---|---|
| `isdlna` | setting `0x7D`, `/setting/dlna/dlnaFlag`, default 1 | yes |
| `ps2emusave` | setting `0x64`, `/setting/game/ps2emuSaveUtility`, default 0 | no |
| `hakoniwa`, `videoedit` | no remote play, and release target not 2, 3 or 6 | yes |
| `nopremo` | no remote play | yes |
| `nogold` | no PlayStation Plus | yes |
| `fnregist` | not both signed in and in remote play | yes |
| `nplogin`, `newchat` | signed in | no |
| `npaccount` | the user has an account | no |
| `welcome` | always for `psn` and `game`; bits 4 and 8 of a user setting (`0x8D`) for `video` and `tv` | `psn`, `game` |
| `ingame`, `screenshot`, `avcroom` | a running game, or a chat room | no |
| `ex` | lists stored content | nothing stored |

Setting numbers map to registry keys through the pairs at vsh `0x691190`; the key records, with defaults, are 0x1C bytes each around vsh `0x6CD1F4`.

### Rows

The type table is at `0x27B9E0`. In each class's vtable, slot 17 fills the row in and slot 12 receives an image loaded from a file.

| Type | Builder | Icon | Title |
|---|---|---|---|
| `x-xmb/xmlpoweroff` | `0x18BC78` | glass `0x37` | `msg_power_off_console2` |
| `x-user/user` | `0x8E164` | glass `0x2A` to create one, else the user's picture | `msg_new_user_create`, or the name |
| `x-xmb/folder-pixmap`, `xmlmcutility`, `xmlpsp2appdata`, `xmlsavedata-*` | `0x85320` and others | `icon_notation` | `title_rsc` |
| `x-xmb/module-action` | `0x8B894` | `icon_notation` | `title_rsc` |
| `x-xmb/xmlwebbrowser` | `0x19A0D4` | `icon_notation` | `title_rsc` |
| `x-xmb/xmlplaylist` | `0x1895E0` | glass `0x26` | `msg_playlists` |
| `x-xmb/xmlhakoniwa` | `0x175FC8` | `hakoniwa.png` | `msg_photo_gallery` |
| `x-xmb/xmlbddatamgmt` | `0x1689B0` | glass `0x3F` | `msg_bd_data_utility` |
| `x-xmb/xmleditingvideo` | `0x172C7C` | glass `0x44` | `msg_video_editor_and_upload` |
| `x-xmb/xmlpremo` | `0x18C3E4` | glass `0x25` | `msg_psp_connection` |
| `x-xmb/xmltrophy` | `0x198AD0` | glass `0x28` | `title_rsc` |
| `x-xmb/xmlplus` | `0x18A41C` | `tex_ps_plus_invitation` | `msg_ps_plus_psn` |
| `x-xmb/xmlnpsignup`, `regcam_reg` | `0x186A98` | `tex_Sign_Up` | `msg_signup` |
| `x-xmb/xmlnpsignup`, `commerce_new` | `0x186A98` | `item_tex_ps_store` | `msg_ps3_portal` |
| `x-xmb/xmlwelcome`, `game` | `0x19B98C` | `item_tex_ps_store` | `msg_ps3_portal` |
| `x-xmb/xmlwelcome`, `psn` | `0x19B98C` | `yourchannels.png` | `msg_your_channel` |

`icon_notation` names a glass icon through the table at `0x27C088`; unknown names give 3.

Icons are `grid[0x10F]` × `grid[0x115]` (194), and text starts at `grid[0x12E]` (116). The Store and Plus icons are instead 160 × 160 and What's New 164 × 127, in units of factor 5. Images other than Photo Gallery's fade in over 200 ms.

Where we differ: the firmware first shrinks `hakoniwa.png` to 178 pixels and `yourchannels.png` to 160 before drawing them at the sizes above; we draw the originals at those sizes. The save data and PS Vita rows also show the name of the user who is logged in, as a description.

## Settings

Traced from a disassembly, as this module is not in the Ghidra project.

`0x6D08` receives the list and the row to focus. It builds the rows, calls `SetItemType(1)`, and sets them all at once, without animation. `0x6148` fills a row in from the table at `0x8F40`, whose 0x28-byte entries hold the plugin to open, the icon, the title, the description and the id:

| Id | Icon | Title | | Id | Icon | Title |
|---|---|---|---|---|---|---|
| 0 | 9 | `msg_update` | | 9 | 57 | `msg_power_saving_setting` |
| 3 | `tex_edy` | `msg_edyviewer` | | `0xA` | 16 | `msg_pd_setting` |
| 1 | 14 | `msg_game_setting` | | `0x10` | 11 | `msg_printer_settings` |
| 2 | 10 | `msg_video_setting` | | `0xB` | 17 | `msg_display_setting` |
| 4 | 12 | `msg_music_setting` | | `0xC` | 18 | `msg_sound_setting` |
| 5 | 43 | `msg_chat_setting` | | `0xD` | 19 | `msg_security_setting` |
| 6 | 13 | `msg_console_setting` | | `0xF` | 21 | `msg_remoteplay_setting` |
| 7 | 24 | `msg_theme_settings` | | `0xE` | 20 | `msg_net_setting` |
| 8 | 15 | `msg_datetime_setting` | | `0x11`–`0x13` | | debugging tools |

`0x596C` decides which appear, starting from the id list at `0x8624`:

- `vsh::GetReleaseTarget` removes ids. We take the default case, which only removes the debugging tools. That retail consoles reach it is an inference: the values with cases of their own remove rows that retail consoles are known to have.
- Edy goes unless the target id is `0x83`, Japan.
- During remote play, 0, 3, 2, 5, 6, `0xA`, `0xB` and `0xE` go.

Icons are `grid[0x364]` × `grid[0x365]` (176) and text starts at `grid[0x12E]`. Style `0x58` is 0, so only the focused row shows its description.

## Not done

- What rows do when chosen, and the option menu.
- Choosing a user (see [users.md](users.md)), and restoring the last focused row.
- Stored content, discs, and anything that needs the network.
- The background picture and explanation behind a focused Store, Photo Gallery, What's New or Sign Up row (`0x1A1D84`), and the explanation under Remote Play (`0x18C3E4`).
- The registry. Settings have their default values.
