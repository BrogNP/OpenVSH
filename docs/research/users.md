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
| The picture | `grid[0x12C]` × `grid[0x12D]` (90 × 90). `user_tex_load` until it has loaded |
| `user_tex_load_shadow` | Behind the picture at (3, -3), as large, subtracted at 0.9 |
| The name | At x = `grid[0x12E]` (116) |
| `tex_indi_Me` | For the user who is logged in: `grid[0x160]` × `grid[0x142]` (300 × 44) around the picture's centre. The image has its diamond at the left end |
| `user_tex_login` | For the user in `defaultLoginUserId`. Not done, as nothing sets that yet |

## Not done

- Creating, changing and deleting users. The console does this in `user_plugin.sprx`, with `osk_plugin.sprx` for the name.
- Choosing a user row (`0x8DB08`), which logs in or asks before switching, and the choice at the start when there are several.
- Our registry runs out of space for keys (`0xFFA0` bytes) after 11 users. Whether the console reaches 16 has not been checked.
