# Module architecture

OpenVSH keeps the firmware's module boundaries, names and paths. Each `.sprx` we reimplement becomes one shared library, and resources are read from the user's own firmware.

## What the firmware does

Read from the 4.93 `vsh.elf` and `xmb_plugin`:

- **The core is one executable.** `vsh.elf` registers 22 libraries from its own image at startup. PAF, `vshmain` and `vshcommon` calls resolve to code inside it. The firmware has no separate `paf.sprx`, `vshmain.sprx` or `vshcommon.sprx`.
- **Modules load by path.** `0x00369678` keeps a table of loaded modules keyed by path. A second request for the same path returns the existing module and increases its reference count.
- **Plugins are views.** `0x0036561C` takes a view name, a module path, a resource path and a loaded callback. One module can hold several views: `basic_plugins.sprx` holds `system_plugin`, `msgdialog_plugin` and `impose_plugin`, among others.
- **Plugins talk through numbered interfaces.** `paf::View::Find(name)` followed by `GetInterface(id)` returns a function table, or null if it is missing. The XMB's id is `0x584D4232` (`XMB2`).
- **Layout is data.** `xmb_plugin_normal.rco` defines the pages, the `xmenu` widget and the ten category lists. It binds events to native code by name, such as `native:/Bar::onCursorMove`.

### How a plugin loads

1. A worker thread loads the module and calls `module_start`, whose argument points to a `paf::Module*`. The plugin registers a table of four callbacks on it, normally as interface 1. A module with several plugins registers one table for each, and the view's parameters say which to use.
2. The same thread loads the RCO, then calls the first callback with the new view (`paf::View::View`, `0x00365AD0`).
3. The main thread adds the view to the list, calls the second callback, then calls the function supplied by whoever requested the view.
4. The fourth callback runs before the view is destroyed. When the third runs has not been traced.

## What we build

| Firmware | OpenVSH |
|---|---|
| `vsh.self`, including PAF, `vshmain` and `vshcommon` | `vsh.exe`, which exports those libraries to plugins |
| `/dev_flash/vsh/module/NAME.sprx` | `NAME.dll`, or `NAME.so` on Linux |
| `/dev_flash/vsh/resource/...` | The same file, read from the user's firmware folder |

Rules:

1. **Keep firmware paths in shell code.** Code asks for `/dev_flash/vsh/module/xmb_plugin.sprx`. Only the path resolver knows this means a DLL.
2. **Keep the loading rules.** Load by path, count references, find views by name and interfaces by id.
3. **Read layout from RCO files.** Do not hardcode positions, text, category order or event bindings that the RCO supplies.
4. **Report missing modules.** A plugin we have not written fails to load and is logged by name. It is not replaced by a silent stub.
5. **Keep firmware folders read-only.** Settings and other writable data go in a separate folder.
6. **Keep platform code out of plugins.** Plugins use PAF. Only the platform layer uses Win32 or Vulkan.

In CMake, `vsh` sets `ENABLE_EXPORTS` and each plugin is a `MODULE` library linked against it. This gives plugins the same relationship to the executable on Windows and Linux. All binaries must be built with the same compiler and runtime, because PAF classes cross the boundary.

## Source layout

| Folder | Contents |
|---|---|
| `src/paf` | PAF: modules, views, jobs, RCO files, timers, key repeat, layout tables, widgets, sound |
| `src/cxml` | QRC archives |
| `src/custom_render_plugin` | `custom_render_plugin.sprx`: the wave, sparkles, backdrop, icons and boot sequence |
| `src/basic_plugins` | `basic_plugins.sprx`: only what fades the background and names the menu sounds, in `system_plugin` |
| `src/paf_ext` | `paf_ext.sprx`: plays the boot sound, with an AC-3 decoder |
| `src/raf` | `raf.sprx`: plays the boot logo from `coldboot.raf` |
| `src/xmb_plugin` | `xmb_plugin.sprx`: the category bar |
| `src/explore_plugin` | `explore_plugin.sprx`: the rows of every category but Settings |
| `src/category_setting_plugin` | `category_setting_plugin.sprx`: the rows of Settings |
| `src/sysconf_plugin` | `sysconf_plugin.sprx`: the submenus of Settings, of which Theme Settings and Sound Settings open |
| `src/xmw` | The registry file, `xRegistry.sys` |
| `src/xsetting` | The settings kept in it, with their defaults |
| `src/xmbml` | Reader for the XML files that describe categories |
| `src/vsh` | Startup sequence, frame loop and the side panel for options |
| `src/gfx` | Vulkan |
| `src/platform` | Window, input, audio output, shared libraries and firmware paths |
| `src/pup` | Unpacking an update file |
| `src/xuser` | Users and their folders |
| `src/np` | PSN service: offline, or made-up sample data |
| `src/user_plugin` | `user_plugin.sprx` |
| `src/osk_plugin` | `osk_plugin.sprx`, the window of the on-screen keyboard |
| `src/oskfullkeypanel_plugin` | `oskfullkeypanel_plugin.sprx`, its keys |
| `src/npsignin_plugin` | `npsignin_plugin.sprx` |
| `tests` | Tests, including a real plugin loaded through the normal path |

A new plugin is one `openvsh_add_sprx(name sources...)` call in CMake. It is built to `dev_flash/vsh/module` beside `vsh.exe`.

## First modules

1. `vsh`: path resolver, module and view loader, RCO reader, the PAF widgets the XMB uses, and the frame loop.
2. `custom_render_plugin`: icons and the background.
3. `xmb_plugin`: categories, selection and movement.
4. `basic_plugins`: only the `system_plugin` functions called during startup.
5. `explore_plugin` and its category modules: real category contents.

## Verification

The decompiled binary is the source of truth. RPCS3 is used only for final visual comparison.
