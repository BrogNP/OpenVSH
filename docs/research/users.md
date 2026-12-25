# Users

Traced in 4.93. `xUser` is in `vsh.elf` (`0x487318` to `0x48D6C0`), and is ported in `src/xuser/users.cpp`.

## Where they are kept

Each user has a folder of keys in the registry, `/setting/user/00000001` and so on, and a folder `/dev_hdd0/home/00000001`. Ours are `dev_flash2` and `dev_hdd0` beside `vsh.exe`.

| Key | Holds |
|---|---|
| `/setting/user/defaultLoginUserId` | Who is logged in by itself, -1 for nobody |
| `/setting/user/lastLoginUserId` | Who logged in last |
| `/setting/user/lastCreatedUserId` | The highest number used so far |
| `…/account/enable` | 1 for a user that exists |
| `…/account/utf8name`, `…/account/avatarurl` | The name, and the path of the picture |
| `…/theme/color` | Setting `0x5F`, the colour of the XMB |

`0x48B994` creates a user. It writes the account keys, 62 settings from the table at `0x6CE250` and `account/enable`, then makes the folder with `savedata` in it and writes the name to `localusername`. Four of the settings depend on the region (`0x48A180`). A number is one more than the highest used before. There can be 16 users with names of up to 64 bytes.

## Starting

`0xCD948` shows the XMB. If there are no users, `0xCD85C` first makes one called "User" with the picture `/dev_flash/vsh/resource/explore/user/000.png`, so there always is one. A single user is logged in by itself; with more, `defaultLoginUserId` decides, and without it the console waits for a choice. Then `basic_plugins` `0x88F4` shows that user's theme.

## The rows

`explore_plugin` `0x8E164` fills a row in. Numbers are for 1080 lines.

| Part | Where and how |
|---|---|
| The picture | `grid[0x10F]` × `grid[0x115]` (194 × 194), over 200 ms (`0x8FF2C`). One that is not square keeps its shape: a wide one fills the width, a tall one the height. The console's own have a wide clear edge |
| `user_tex_load` | `grid[0x12C]` × `grid[0x12D]` (90 × 90), until the picture has loaded |
| `user_tex_load_shadow` | Behind `user_tex_load` only, at (3, -3), as large, subtracted at 0.9 |
| The name | At x = `grid[0x12E]` (116) |
| `tex_indi_Me` | For the user who is logged in: `grid[0x160]` × `grid[0x142]` (300 × 44) around the picture's centre. The image has its diamond at the left end |
| `user_tex_login` | For the user in `defaultLoginUserId`. Not done, as nothing sets that yet |

## Choosing a row

`0x8DB08` logs in at once if nobody is logged in. Otherwise it asks first (`0x8F9B4`), if there are at least two users. The question uses the layout of kind 2 in [dialogs.md](dialogs.md). `0x5FA18` puts the XMB in state `0x400` for it, which leaves only the picture of that user (see [settings.md](settings.md)). The answer no sets state `0x40`, and yes sets 0 and then logs in. The mask is `0xDC0`.

## Not done

- Changing and deleting users. `user_plugin.sprx` does this, and creates them.
- Fitting pictures that are not square.
- Whether the bar of the user who is logged in moves along with the picture (see below) is assumed, not traced.
- Our registry runs out of space for keys (`0xFFA0` bytes) after 11 users. Whether the console reaches 16 has not been checked.
