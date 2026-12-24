# VSH startup trace

Status: static trace from the ELF entry point to the call into the XMB plugin's interface, plus the XMB's selection-change callback. The input path between them is in [navigation.md](navigation.md). Nothing here has been checked on a running system yet.

## Baseline

| Item | Value |
|---|---|
| Firmware | 4.93 (project baseline) |
| Ghidra program | `/PS3_OS/02_VSH/Executable/vsh.elf` |
| SDK version in process parameters | `0x00493000`, at `0x006BBE8C` |
| Ghidra image base | `0x00000000`; first segment mapped at `0x00010000` |
| ELF entry | `0x006D5AC8`, a function descriptor |
| First instruction | `0x00010230` |
| Initial TOC | `0x006F5558` |
| Firmware build | `68500,20260108`, from `vsh/etc/version.txt` |
| `vsh.self` SHA-256 (encrypted) | `1a25157ad4cfd9e480f427e9bfa27b60bd784e1f2c08c387061fd9edc1b5dfa1` |
| `xmb_plugin.sprx` SHA-256 (encrypted) | `2f65ff0a5cdeb14151bbb994187aac9c3b8ebd3189c1d574a109a39489edd364` |
| `custom_render_plugin.sprx` SHA-256 (encrypted) | `d0d9d4477f3fa0ce9edf7f1afcdd924f3e11bca03d9e0550fa09a70008820bef` |
| Decrypted `vsh.elf` SHA-256 | `54f6216dd498da243132377b830fa17c74cbe564ec8b8ebd40c0a2b071a525fa` |

The decrypted files were made from the user's 4.93 firmware with scetool 0.2.9 and are kept in `local/fw493/elf`, which git ignores. Their hashes are in `local/fw493/SHA256SUMS`.

The Ghidra copies of `vsh.elf`, `xmb_plugin`, `custom_render_plugin`, `basic_plugins` and `explore_plugin` match these files at every point sampled (two to four 32-byte samples each). This is not a full comparison. Other modules have not been checked.

PAF, `vshmain` and `vshcommon` are part of `vsh.elf` in this firmware. The separate `paf.sprx.elf`, `vshmain.sprx.elf` and `vshcommon.sprx.elf` in the Ghidra project have no matching file in the 4.93 firmware, so do not use them as references.

## Conventions

- Addresses are in `vsh.elf` unless a module is named.
- `library_0xNNNNNNNN` is a function known only by its NID. For PAF, `vshmain` and `vshcommon`, the code is in `vsh.elf`.
- **[I]** marks an inferred name or purpose. Unmarked statements come directly from the decompiled code.
- The path followed is cooperation mode 0. **[I]** This is the normal XMB; mode 2 loads `bdp_plugin`, the disc player.

## 1. Runtime setup

| Address | Caller | Observed effect | Next |
|---|---|---|---|
| `0x00010230` | ELF entry | Loads the TOC, creates a stack frame | `0x00010338` |
| `0x00010338` | `0x00010230` | Initialises TLS, compacts argv and envp to 32-bit pointers, sets up a lightweight mutex and stdio, runs constructors through `0x00010200`, registers exit handlers | `0x000BB0B8`, then `exit` |
| `0x000BB0B8` | `0x00010338` | `main` **[I]**. Initialises PRX support, then registers 22 export libraries from the table at `0x006C0984` | `0x000D3688` |

## 2. Shell initialisation: `0x000D3688`

In order:

1. Parses `--mode=gametool`, `--mode=gametool2` and `--arcade=`.
2. Sets the release target and cooperation mode.
3. Fills `paf::Framework::InitParam` with mode-specific sizes, then constructs `paf::Framework`. The instance is stored at `0x0070F1A4`.
4. Registers the display update callback, `0x000C767C`.
5. Sets the enter/cancel button assignment with `InputDevice_SetKeyAssign`. **[I]** The value comes from the system settings interface.
6. Loads `libsre`, `libadec`, `libac3dec`, `paf_ext`, `qglbase` and `vshmain_ext`.
7. Creates a job queue at `0x0070F270` and starts two jobs (section 3).
8. Calls `0x000D1F7C` to load the base plugins (section 4).
9. Installs the pad filter `0x000D315C`.
10. Enters the frame loop (section 6).

The function restarts from step 3's setup when the shell changes cooperation mode, so it is not strictly run-once.

## 3. Background jobs

| Job | Completion callback | Observed effect |
|---|---|---|
| `0x000D103C` | none | Loads `vshmain_util` and `mms`; checks the hard disk, the media database, and backup and trophy state files. Queued only while `0x0070F180` is 0 |
| `0x000D503C` | `0x000D029C` | Sets up fonts, HTTP and SSL; loads codec and media modules; starts user, login and presence services |

`0x000D029C` clears the pending flag `0x0070F182` and tries the startup gate (section 5).

## 4. Base plugins: `0x000D1F7C`

Requested in this order:

| View | Module | Loaded callback |
|---|---|---|
| `system_plugin` | `basic_plugins.sprx` | `0x000D2954` |
| `custom_render_plugin` | `custom_render_plugin.sprx` | `0x000CD758` |
| `msgdialog_plugin` | `basic_plugins.sprx` | `0x000CC1C8` |
| `impose_plugin` | `basic_plugins.sprx` | `0x000CC42C` |
| `soundvisualizer_plugin` | `soundvisualizer_plugin.sprx` | none |
| `xmb_plugin` | `xmb_plugin.sprx`, with `xmb_plugin_normal.rco` | Not traced. Loaded through `vshmain_0x8BA51EED` |

It then queues a job whose completion callback, `0x000D0230`, clears `0x0070F183` and tries the gate.

`custom_render_plugin` draws the background wave. The wave is therefore requested before the XMB, as a separate plugin.

## 5. Startup gate and handoff to the XMB

`0x000CA06C` passes only when all three flags are zero:

| Flag | Pending work | Cleared by |
|---|---|---|
| `0x0070F182` | Startup job | `0x000D029C` |
| `0x0070F183` | Base plugin requests | `0x000D0230` |
| `0x0070F185` | Boot sequence **[I]** | `0x000D01B4` |

When it passes, `0x000CF368` runs. In mode 0 it:

1. Checks for conditions that need a screen first, such as a disk problem, a pending software update or first-time setup **[I]**. Most of these return early, and their callbacks call `0x000CF368` again.
2. If `0x0070F181` is 0, calls `0x000CD628`, which starts a sequence in `custom_render_plugin` and sets `0x0070F185`. **[I]** This is the cold boot animation. `0x000CD758` can also start it as soon as the plugin loads.
3. When that sequence ends, `0x000D01B4` sets `0x0070F181`, clears `0x0070F185` and tries the gate again.
4. With `0x0070F181` set, calls `0x000CD948`.

`0x000CD948` finds the `xmb_plugin` view and requests its interface `0x584D4232` (ASCII `XMB2`). It calls the first entry in that interface with `0x10`, or `0x11` for some restart cases. **[I]** This makes the XMB visible. The trace leaves `vsh.elf` here.

## 6. Frame loop

Inside `0x000D3688`, while `0x000D2A78` returns nonzero:

1. Read the frame time from `paf::PhTimer::GetFrameTime` and convert it to milliseconds.
2. `paf_0x59BDA198(ms, framework)`
3. `paf_0x85D1D23B(ms, framework)`
4. Compare the counter `paf_0xA6565359` with its previous value; raise a fatal error if it changed unexpectedly.
5. `0x000BBB44`
6. `vsh::ScreenSaver_CheckTimer`
7. `0x000C3BB4`
8. `0x000D33EC(ms)`: play-time bookkeeping, including an hourly notice using the `korea_legal` label.
9. `paf_0x0EAA28B8(ms, framework)`

The three PAF calls are at `0x00356F20`, `0x00356F94` and `0x00356EFC`. The first handles display buffers. The second runs queued calls, input, update and draw, in that order. The third has not been read; **[I]** it finishes the frame.

The pad filter `0x000D315C` looks for a button combination that saves a screenshot. It is not the navigation handler.

## 7. Selection change in `xmb_plugin`

Addresses in this section are in `/PS3_OS/03_Plugins/Explore_XMB/xmb_plugin.sprx.elf`.

`xmb_plugin_normal.rco` binds widget events to names, and a table in the module maps each name to code:

| Event | Function |
|---|---|
| `Bar::onPush` | `0x00009CC0` |
| `Bar::onScrollOut` | `0x00009D40` |
| `Bar::onScrollIn` | `0x00009DB0` |
| `Bar::onContextMenu` | `0x00009E20` |
| `Bar::onCursorMove` | `0x0000A3E8` |

`0x0000A3E8` receives two category and item pairs, at event offsets `0x0C`/`0x10` and `0x14`/`0x18`. The first is the new selection and the second is the old one, as set by `PhXmBar` in `vsh.elf`.

1. It works out a direction. 0 is left, 1 is right, 2 is up and 3 is down.
2. It calls `0x00002638`, which passes the selected item's widget to another interface as event 9. The receiver is not identified.
3. If the category is unchanged, it calls that category's handler at table offset `0x1C`.
4. If the category changed, it calls the second pair's category at `0x24`, then the first pair's category at `0x20`. These are leave and enter.

This callback reports a move that PAF has already started. See [navigation.md](navigation.md).

## Unresolved

- The third PAF frame call.
- The first-time checks in `0x000CF368` and the boot sequence it starts.
- What `0x10` and `0x11` mean to the `XMB2` interface.
- What receives event 9 when the selection moves.
- The display update callback `0x000C767C`, and `0x000BBB44` and `0x000C3BB4` in the frame loop.

## Next step

Build the `xmenu` and list widgets from `xmb_plugin_normal.rco`. This needs the attribute layout of each RCO node type, which `PafBuildRcoWidget` (`0x0035F82C`) reads.
