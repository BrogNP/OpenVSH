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

`vsh.exe` runs the startup sequence and loads `xmb_plugin`, whose category bar follows left and right, and `custom_render_plugin`, which draws the category icons with a port of the console's glass shader. The selected category shows its name in the console's font, in US English for now. The items under each category do not exist yet. The icons look dark because they tint what is behind them, and the wave does not exist yet. `--show-layout` draws a box where each icon belongs. The other plugins do not exist yet and are reported as missing.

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
