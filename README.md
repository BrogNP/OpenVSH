# OpenVSH

OpenVSH aims to reproduce the everyday operation of the PS3 shell as closely as possible on x86-64. Windows is the first target. A dedicated Linux gaming session is a longer-term goal.

## Build and run

You need Windows, Visual Studio with C++, CMake 3.25 or newer, a GPU with Vulkan 1.3, and your own 4.93 `dev_flash` folder. The first configure downloads zlib, volk, glslang, FreeType and the Vulkan headers.

```
cmake -S . -B build -DOPENVSH_FIRMWARE_DIR=<dev_flash folder>
cmake --build build --config Debug --parallel
ctest --test-dir build -C Debug -j 2
build\Debug\vsh.exe
```

CMake writes the firmware folder to `firmware.txt` beside `vsh.exe`. Edit that file, set `OPENVSH_FIRMWARE` or pass `--firmware <folder>` to use another.

Settings are kept in `dev_flash2/etc/xRegistry.sys` beside `vsh.exe`, in the console's own format. Delete `dev_flash2` to go back to the defaults.

`vsh.exe` plays the cold boot sequence with its logo and sound, then shows the XMB over the wave, whose colours follow the clock. The clock is at the top right. The arrow keys or a controller (Xbox, DualShock 4 or DualSense, with the directional buttons or the left stick) move through the categories and their rows, with the menu sounds. Choosing a row does nothing yet, and text is in US English only. Plugins that do not exist yet are reported as missing.

The wave needs one table from inside the firmware's `custom_render_plugin.sprx`. Decrypt that file with your own tools, run the script below, then configure CMake again. Without the table there is no wave and there are no sparkles.

```
python tools/extract_wave_start.py <decrypted elf> local/fw493/wave_lines_start.bin
```

Options for development:

| Option | Effect |
|---|---|
| `--skip-boot` | Goes straight to the XMB |
| `--time 2026-08-02T23:00` | Sets the clock |
| `--keys RR.D` | Presses left (`L`), right (`R`), up (`U`), down (`D`), cross (`X`) or circle (`O`) by itself; a dot waits |
| `--frames 300` | Quits after that many frames |
| `--record-sound <file>` | Writes what is played as raw 32-bit floats at 48 kHz |
| `--show-layout` | Draws a box where each category icon belongs |

## Follow the entry point

Start with the decrypted VSH executable and PS3 libraries already loaded in Ghidra. Follow startup from the executable entry point to the first frame where the shell responds to navigation. Let the observed call sequence guide implementation order.

1. Record the firmware version, executable hash, and Ghidra image base so addresses can be reproduced.
2. Locate the executable entry point. Check whether it points to code or a PowerPC function descriptor. Record the first instruction address and any initial TOC context.
3. Trace startup calls in order. Separate runtime setup from shell initialization and resolve imports against the loaded libraries.
4. Follow thread creation, callback registration, and module loading across boundaries. Identify what creates the initial UI, presents the first frame, and handles the first navigation input.
5. Implement the smallest native startup path supported by the trace. Document any temporary stubs and the behaviour they omit.

Keep the trace in `docs/research/startup.md`. For each step, record the module, address, caller, observed effect, and next call or callback. Mark inferred names and unresolved branches explicitly.

**First milestone** — Trace one navigation input from startup through the visible selection change, then reproduce that sequence in the Windows build.

## Parity before customization

Firmware 4.93 is the baseline. Compare the same input sequences on the reference system and OpenVSH. Check initial focus, navigation order, held-button repeat, transition timing, cancellation, and focus restoration. Record mismatches and turn repeatable cases into regression tests.

Keep PC-specific features such as game discovery and custom launch actions optional so the baseline remains easy to test.

## Native architecture

Use C++23, CMake, and Vulkan. Keep window creation, input, audio, and process launching behind small platform interfaces. Start with Win32 and keep Windows types out of shell logic. Avoid a hard dependency on SDL or a particular Linux compositor. Match the firmware's module layout, with one shared library per reimplemented `.sprx`; see `docs/architecture.md`.

## Background waves

Reproduce the original PS3 wave. Use [Nagare](https://github.com/bungholesurfers/Nagare) (MIT) as the reference and port it to C++23 and Vulkan. See `docs/research/wave.md` for its known differences from the console and how to close them. Keep the background renderer independent of shell startup.

## Research materials

Keep firmware binaries, extracted assets, and Ghidra projects local. Store research notes, behavioural tests, and original implementation code in this project.
