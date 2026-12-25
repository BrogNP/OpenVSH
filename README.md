# OpenVSH

![The XMB in OpenVSH, with the Settings category selected](docs/screenshot.png)

OpenVSH is a faithful port of the latest PS3 shell (VSH, firmware 4.93) to PC. It is meant as an accurate base that you can modify for your own purposes, such as adding support for your own game library.

The end goal is a complete UI: every Settings menu, and all of PAF, the console's UI framework, ported. Much of it is still missing.

Some things a real PS3 does are stubbed on purpose:

- signing in to PSN;
- installing and running PS3 software, including apps such as YouTube;
- anything that depends on the console's hardware, such as HDMI or SCART output settings.

Windows is the first target. A dedicated Linux gaming session is a longer-term goal.

## Getting started

You need Windows, a GPU with Vulkan 1.3, the [Microsoft Visual C++ Redistributable (x64)](https://aka.ms/vs/17/release/vc_redist.x64.exe) and the 4.93 `PS3UPDAT.PUP`.

The first time `vsh.exe` starts with no firmware, a setup window asks for the PUP. Choose it or drop it on the window. Its `dev_flash` is unpacked into the `dev_flash` folder beside `vsh.exe`, apart from the console's programs, which OpenVSH replaces with its own libraries. Keep `vsh.exe` in a folder you can write to. Installed firmware is never replaced: to install again, unzip OpenVSH into a new folder.

To build it yourself, see [CONTRIBUTING.md](CONTRIBUTING.md).

## What works so far

It is an early base. Today you can move through the XMB and view what is in it, and change very little.

- First-start setup from a `PS3UPDAT.PUP`
- The cold boot sequence, with its logo and sound
- The XMB: categories, rows, icons, text, menu sounds and the clock
- The wave and sparkles, in colours that follow the time
- Theme Settings: changing the colour of the XMB, which is saved for the user
- The PSN sign-in page. There is no server, so it only signs in with `--sample-friends`
- Users: creating one and logging in as another
- The on-screen keyboard, in English, beside the PC's own keyboard
- Sound Settings: turning the key tone on and off

Not yet: most other rows and Settings menus, and languages other than US English. Parts that do not exist yet are reported in the log as missing.

## Controls

Use the arrow keys, or an Xbox, DualShock 4 or DualSense controller (directional buttons or left stick). On the keyboard, Enter is cross, Esc or Backspace is circle, Tab is triangle and Space is square. F11 switches to full screen and back. The picture stays 16:9, with black bars where the window has another shape.

## Your data

The first start makes a user called "User", as on the console. Settings are kept in `dev_flash2/etc/xRegistry.sys` beside `vsh.exe`, in the console's own format, and users have a folder in `dev_hdd0/home`. Delete both to go back to the defaults.

## Problems

Fatal errors are shown in a message box. Everything else is written to `vsh.log` beside `vsh.exe`.

## Made with AI

This project was built with the help of AI.

## Documentation

- [CONTRIBUTING.md](CONTRIBUTING.md): building, ground rules and releases
- [docs/architecture.md](docs/architecture.md): how firmware modules map to DLLs
- [docs/research/](docs/research/): what has been learned from the firmware

The background wave is ported from [Nagare](https://github.com/bungholesurfers/Nagare) (MIT).

## License

[MIT](LICENSE): use, change, fork and share the code as you like, keeping the copyright notice. It does not cover the firmware, or Sony's keys in `src/pup/keys.h`. Third-party code is listed in [THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt).
