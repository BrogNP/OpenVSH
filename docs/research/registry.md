# The registry

Where the console keeps its settings. Traced in the 4.93 `vsh.elf`; every address is from there unless noted.

Two layers, both inside `vsh.elf`:

- **xRegistry** (`xmw::Registry`, exported from `0x514224`) stores keys such as `/setting/system/language` in `/dev_flash2/etc/xRegistry.sys`.
- **xsetting** numbers the settings, gives each a default, and groups them in interfaces such as `xSettingSystemInfoGetInterface`. Plugins use this layer.

## The file

Big endian, 0x40000 bytes. A file shorter than 0x3FFFF is rejected (`0x5463F4`).

| Offset | Contents |
|---|---|
| 0 | `BCADADBC 00000090 00000002 BCADADBC` |
| 0x10 | Keys |
| 0xFFF0 | Number of keys, number of values, `0x40000`. The first two have a checksum in their upper half. Written only when the registry is made (`0x531C74`) |
| 0x10000 | Values |

A key (`0x5326D4`, `0x531344`):

| Size | Contents |
|---|---|
| 2 | Checksum of the path |
| 2 | Length of the path, at most 0x3FF |
| 1 | What it holds: 1 number, 2 string, 3 binary or folder. 0 for the keys a new registry starts with |
| *n* | The path, then a zero |

A value (`0x532468`, `0x531EA4`):

| Size | Contents |
|---|---|
| 4 | Its key, as an offset from 0x10 |
| 2 | Checksum of the whole record, with this field as zero |
| 2 | Length of the data, at most 0x7FFF |
| 1 | 1 number, 2 string, 3 binary, 0xFA deleted |
| *n* | The data, then a zero |

- Each list ends with `AA BB CC DD EE` and the upper half of the position after the mark (`0x53746C`).
- The checksum is CRC-16/CCITT (polynomial 0x1021) starting from 0x10FA (`0x537314`).
- Folders are keys of their own, without a value.
- A new number replaces the old one in place. Any other value is removed and added at the end.
- An older header, `BCADADBC 00000080 00000001 BCADADBC`, marks a file whose checksums are not checked (`0x538664`).
- When the keys pass 0xFFA0, they continue at 0x80000 (`0x534380`).

## Starting

1. If the file is missing or too short, `0x530354` restores `etc/backup/xRegistry.sys`. If it is damaged, `0x5374AC` first keeps a copy as `xRegistry.sys.val`.
2. Without a usable backup, `0x52D088` makes a new registry from the 122 keys at `0x6D11B4`.
3. `0x47FA64` reads the console's region. If the hardware does not answer, it takes `0x84`, the American one.
4. If `/setting/categoryVersion` is missing, `0x47EFFC` adds every missing setting, `0x47F268` puts the ones that can be reset at their defaults, and the version becomes `0x45004`. The nickname becomes `PS3-` and three digits from the clock.
5. An older version also has its values converted, by eleven functions from `0x47DD4C` to `0x47F9F4`.

A thread copies each change to `etc/backup`.

## The settings

The table at `0x6CA3D0` has 451 rows of 28 bytes: number, path, type (0 number, 1 string), whether it can be reset, default, length, and region row. Unless the region row is 0x29, the default comes from `0x6CD530` instead: rows of 0x48 bytes with a column for each region. `0x47D358` picks the column:

| Region | 83 | 84 | 88 | 89 | 87 | 85 | 86 | 8A | 8E | 8B | 8C | 8D | 8F | A0 | Other |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Column | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 | 12 | 14 | 13 |

Those we use:

| Number | Path | Default in column 1 | Read by |
|---|---|---|---|
| 0x69 | `/setting/system/language` | 1, US English | |
| 0x72 | `/setting/system/buttonAssign` | 1, Cross decides | `VshShellMain`, `0xD3DDC` |
| 0x77 | `/setting/system/soundEffect` | 1, on | `VshShellMain`, `0xD3D70`, and `sysconf_plugin` |
| 0xBB | `/setting/sound/0/multiout` | 0, off | The audio output, which ours does not change yet |

`sysconf_plugin` does not read Audio Multi-Output from the registry. It asks `xSettingAudioGetInterface`, entry `+0x28`, about the output in use, and hides the row if no output is selected (`0xC16A4`). Ours reads and writes this key directly and always shows the row.

## Ours

`src/xmw/registry` is the file and `src/xsetting/settings` the settings. `src/xsetting/setting_table.inc` was generated from the three tables above.

The file is `dev_flash2/etc/xRegistry.sys` beside `vsh.exe`. The user's firmware folder is never written to. Differences from the console:

- The region is always `0x84`.
- Keys past 0xFFA0 are not supported. A file that has them counts as damaged, so it is kept as `xRegistry.sys.val`.
- Settings from older firmware are not converted. Only missing ones are added.
- The backup is written at once, not from a thread.

A file from a real console has not been tried.

## Still to trace

- The keys of each user, under `/setting/user`.
- The conversions from older versions.
