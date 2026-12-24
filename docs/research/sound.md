# Sound

Addresses are from 4.93: `vsh.elf` unless a module is named.

## Menu sounds

The clips are in `system_plugin.rco`, in the table of type `0x600`. Each node of type `0x601` holds a format (1), a channel count, the total size, the offset, then a size and offset for each channel. A channel is a VAG file: a header of `0x30` bytes, which the firmware skips, then PlayStation ADPCM at 48 kHz.

| Clip | Channels | Used for |
|---|---|---|
| `snd_cursor` | 2 | Every move in the XMB |
| `snd_decide` | 2 | Opening a row's options, and choosing one |
| `snd_cancel` | 2 | Closing a submenu or its options |
| `snd_category_decide` | 2 | Opening a submenu |
| `snd_option` | 2 | The side panel opening |
| `snd_error` | 2 | 80 bytes, all silent |
| `snd_system_ok`, `snd_system_ng` | 2 | Not used here yet |
| `snd_trophy` | 1 | Not used here yet |

### Who plays what

- The category bar raises `0x80007` before Left or Right changes the category, and only if there is a category to go to (`PhXmBar::OnKeycode`, `0x3AF01C`). PAF answers with the default sound the view keeps at `+0xF8`.
- A list raises `0x80008` before Up or Down moves the focus. `0x3AE550` gives each list a handler that passes this to the bar as `0x80007`. Settings keeps that handler.
- `explore_plugin` replaces the handler on its lists with one that plays `snd_cursor` by name (`0x57BB0`).
- `basic_plugins` fills the default sounds of every view with a hook (`0x6ED4` there). The offsets are:

| Clip | Offsets |
|---|---|
| `snd_cursor` | `+0xEC`, `+0xF0`, `+0xF8` (XMB moves), `+0x100`, `+0x110`, `+0x11C` (menu moves) |
| `snd_decide` | `+0xE4`, `+0xFC` (choosing a row), `+0x10C`, `+0x118` (choosing in a menu) |
| `snd_cancel` | `+0xE8`, `+0x104`, `+0x108`, `+0x114` (menu cancel) |
| `snd_category_decide` | `+0xF4` (pressing a button on a category) |


So every move plays `snd_cursor` once, and pressing against the end of a row plays nothing.

Ours keeps one set of default sounds for all views, since the hook gives them all the same names.

### Playing

`0x35DE60` plays a clip by name. There are eight voices.

| | Stereo (`0x42B858`) | Mono (`0x42BAC0`) |
|---|---|---|
| Voices taken | Two, one for each side | One, for both sides |
| Copies already playing | All are released | The oldest is released if there are two or more |
| Too few free voices | Nothing plays | Nothing plays |

A released voice fades to silence over 224 samples, 4.7 ms (`0x4416E0`).

The decoder and mixer are at `0x440FCC`. A block is 16 bytes and gives 28 samples. The high half of byte 0 chooses the predictor and the low half is the shift. If byte 1 is 7, the block is not decoded. Samples are divided by 32767 and added to the left and right speakers.

`0x42A21C` turns menu sounds off and on, and counts how often it has been told to.

## Boot sound

`custom_render_plugin` `0x15DC4` starts it with the boot logo. It plays `coldboot_multi.ac3` if the only active output has 6 or 8 channels (`0x38F4`), and otherwise `coldboot_stereo.ac3`. The player is a `PhMicon` from `paf_ext.sprx`, without repeat and at full volume.

Menu sounds are off from here until `anim_coldboot_Finished`, 10 s later, which also destroys the player. The XMB appears earlier, so moves in it are silent for the first few seconds.

Both files are 48 kHz AC-3 at 640 kb/s, with 313 frames. Their dialogue level is 31 and they have no dynamic range commands, so a decoder has no volume to apply.

## Our AC-3 decoder

`src/paf_ext/ac3.cpp` follows ATSC A/52. Its bit allocation tables were compared with those in `libac3dec.sprx`:

| Table | Offset in the decrypted ELF |
|---|---|
| Log addition | `0x1B580` |
| Decay, gain, dB per bit, floor | `0x1B780` to `0x1B7DF` |
| Hearing threshold, 48 kHz | `0x1B7F0` |
| Allocation | `0x1B940` |
| Band edges | `0x1B9E0` |

Compared with FFmpeg, both files decode in full. The low frequency channel is identical. The others differ by about -87 dB, which is the random noise that AC-3 puts in place of values it did not store.

## Output on Windows

`src/platform/win32/audio.cpp` plays through the default device and follows it when it changes. Whether there are 2 or 6 channels is decided once, at startup. Without a device, sounds still run and end on time.

`vsh --record-sound <file>` writes everything that is played as raw 32-bit floats.

## Not done

- Sounds from themes.
- Two calls around the start of the boot sound (`paf_0xE33AADB2`, and the stub at `0x86570` in `custom_render_plugin`), whose purpose is not known.
