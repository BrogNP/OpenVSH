# Background wave: source and fidelity

## Decision

Use [Nagare](https://github.com/bungholesurfers/Nagare) as the reference for the wave, particles, backdrop and post-processing. Reviewed at commit `f549bf8d3e2bbc8c633f742d6babb35023fe2c69`.

- **License:** MIT. Any code we copy or port must keep its copyright and permission notice (© 2025 Mart, © 2026 Fran).
- **Origin:** Nagare ports [faquino/PlayStation-3-XMB](https://github.com/faquino/PlayStation-3-XMB), which reverse-engineered firmware 4.93 and checked its results against RPCS3 savestates and frame captures. This matches our baseline.
- **Language:** Rust. The scene library, `native/scene`, also depends on egui, winit and wgpu.

## Known differences from the console

These come from Nagare's own notes and source. We have not measured them independently.

| Part | Difference | How to close it |
|---|---|---|
| Starting shape of the wave lines | Generated, because the console's starting state is firmware data. The band is about a tenth thinner, and nearer at first | Read the state from the user's own 4.93 `custom_render_plugin` (the source gives `0x97C18`). The research reports a match to the hundredth when it is used |
| Month backdrop textures | Curve fits by default | Load from the user's `lines.qrc`; Nagare already supports this |
| Sparkle rainbow texture | Fitted by default | Load from the user's `lines.qrc`; Nagare already supports this |
| Rim light texture | Fitted, within 0.6 levels of 255 (rms) | Load from the user's `lines.qrc` if needed |
| Simulation steps | Capped at four per frame by default; the console has no such cap | Remove the cap |
| Glare and wave buffer filtering | Simplified filtering; glare levels added in one pass | Compare with captures before changing |
| Icon motion that disturbs the particles | Modelled, not measured | Drive it from the real XMB icon motion once that is traced |

Nagare also has its own additions, such as a disco ball, bloom and auto exposure. OpenVSH leaves these out.

## What we did about them

`src/custom_render_plugin` holds the port. It differs from the table above as follows:

- The start comes from the user's firmware, and all textures come from `lines.qrc`. Nothing is fitted.
- Icons disturb the sparkles as they move, and so do menu steps. The Settings rows do not send menu steps yet, because `category_setting_plugin` has not been traced that far.
- The filtering of glare and wave buffers follows Nagare and has not been compared with a console.

Tests cover the settings reader, the lookup tables, the clock, the projection, and that the same start always gives the same wave. The picture has been checked by eye at several times of day and in two months. It has not been compared with a console or RPCS3.

Not done: the settings for music and games, themes, and the motion sensors.

## Integration

Port the simulation and shaders to C++23 and Vulkan, rather than linking the Rust library. That keeps one renderer and one device, and avoids the egui, winit and wgpu dependencies. Check the port by comparing its line state and mesh with Nagare's for the same inputs.

Firmware data is read from the user's own files at run time and never stored in this repository.

## Where the data comes from

The user's 4.93 `vsh/resource/qgl/lines.qrc` (SHA-256 `dc6f6e303a930d03cb110c7dc6aa15968401ca27a4745025a9c73baf583fb685`) unpacks with zlib and needs no decryption.

| Data | Source | Use |
|---|---|---|
| Wave, particle, backdrop and HDR settings (`.mnu`), including the day, night, boot, game and music sets | `lines.qrc` | Read directly |
| Month backdrops, rim light, noise and sparkle textures | `lines.qrc` | Read directly |
| Shaders (`.vpo`, `.fpo`) | `lines.qrc` | Compiled for the PS3 GPU. Reimplement for Vulkan, using Nagare as the reference |
| Wave surface and particle programs (`spline.elf`, `particles.elf`) | `lines.qrc` | SPU code. Reimplement in C++, using Nagare as the reference |
| Starting state of the wave lines | `custom_render_plugin.sprx`, not `lines.qrc` | The installed file is encrypted, so the state is extracted from a decrypted copy |

### Starting state of the wave lines

In the decrypted 4.93 `custom_render_plugin.sprx.elf`, at `0x97C18`: 361 positions, followed at `0x98D04` by 361 velocities. Each is three big-endian 32-bit floats, 8,664 bytes in total. This replaces Nagare's generated start.

`tools/extract_wave_start.py` writes it to `local/fw493/wave_lines_start.bin`. The build copies it beside our plugin as `custom_render_plugin.wave`. It is firmware data, so do not commit it.
