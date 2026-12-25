# Contributing

OpenVSH is a faithful port of the PS3 shell (VSH) to PC, meant as a base that people modify for their own purposes. In this project the goal is what the console does, not what would be nicer. New features and PC conveniences, such as game library support, belong in your own fork.

PSN sign-in, installing and running PS3 software, and hardware features such as HDMI or SCART settings are out of scope: stub them. Their menus should still look and behave like the console's as far as they can.

## The goal

A complete UI: every Settings menu and all of PAF ported. A menu whose function is stubbed is still part of that, so build the menu.

## Ground rules

- **Firmware 4.93 is the baseline.** Every address and constant comes from it.
- **The decompiled binary is the source of truth.** Don't guess behaviour. RPCS3 is only used for a final visual comparison.
- **One library per `.sprx`.** Each firmware module becomes one DLL with the same name and path. Read [docs/architecture.md](docs/architecture.md) before adding one.
- **Never commit Sony's files.** No firmware, decrypted modules, extracted assets or Ghidra projects. The only keys in the project are the ones 4.93 needs, in `src/pup/keys.h`; don't add others. Keep them in `local/`, which is ignored.
- **Say what is missing.** An unimplemented plugin or function is logged. A deliberate stub is logged too, not silent.

## Setting up

You need Windows, Visual Studio with C++, CMake 3.25 or newer, a GPU with Vulkan 1.3, and your own 4.93 `PS3UPDAT.PUP`. The first configure downloads zlib, volk, glslang, FreeType and the Vulkan headers.

```
cmake -S . -B build
cmake --build build --config Debug --parallel
build\Debug\vsh.exe <PS3UPDAT.PUP>
ctest --test-dir build -C Debug -j 2
```

The first start unpacks the firmware to `dev_flash` beside `vsh.exe`, as in a release. Later starts need no argument. `Debug` and `Release` each have their own. Until it is there, the test that reads firmware files is skipped, so install it before sending a change.

Options for development:

| Option | Effect |
|---|---|
| `--firmware <folder>` | Uses another `dev_flash` folder, as does `OPENVSH_FIRMWARE` |
| `--skip-boot` | Goes straight to the XMB |
| `--time 2026-08-02T23:00` | Sets the clock |
| `--keys RR.D` | Presses left (`L`), right (`R`), up (`U`), down (`D`), cross (`X`) or circle (`O`) by itself; a dot waits |
| `--frames 300` | Quits after that many frames |
| `--record-sound <file>` | Writes what is played as raw 32-bit floats at 48 kHz |
| `--show-layout` | Draws a box where each category icon belongs |
| `--sample-friends` | Fills the friend list with made-up entries |

## Reverse engineering

Work from the decrypted `vsh.elf` and libraries in Ghidra. Follow the order of calls the firmware makes, and write down what you find in the matching file in [docs/research/](docs/research/):

- the firmware version, executable hash and image base, so addresses can be reproduced;
- for each step, the module, address, caller, observed effect and next call;
- which names are inferred and which branches are unresolved.

## Code

- C++23, CMake and Vulkan. No SDL.
- Windows types stay in `src/platform`. Plugins use PAF only.
- Code asks for firmware paths such as `/dev_flash/vsh/module/xmb_plugin.sprx`; only the path resolver knows that means a DLL.
- Layout, text and category order come from the RCO files, not from constants.
- Keep the build free of warnings (`/W4`).
- List new source files in `CMakeLists.txt`. A new plugin is one `openvsh_add_sprx` call.

## Sending a change

1. Build and run the tests.
2. Add a test for behaviour that can be repeated.
3. In the pull request, say which firmware addresses or files the behaviour comes from.
4. To check parity, give the same input on the console (or RPCS3) and on OpenVSH: initial focus, navigation order, held-button repeat, timing, cancelling and where focus returns.

## Making a release

Build the `Release` configuration and package only these from `build/Release`:

- `vsh.exe`
- `README.md`, `LICENSE` and `THIRD-PARTY-NOTICES.txt`
- the `.dll` files under `dev_flash/vsh/module`

**Do not ship** anything else: the program puts firmware in the same `dev_flash` folder, and `custom_render_plugin.wave` beside the `.dll` files. Players need the Visual C++ runtime and their own update file. The wave table is copied from their firmware when the program starts.
