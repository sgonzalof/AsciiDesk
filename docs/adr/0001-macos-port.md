# 1. Support macOS with a shared core and one native program per system

- **Status:** Accepted
- **Date:** 2026-12-28

## Context

AsciiDesk only runs on Windows. We want the same wallpapers on macOS, with each system's code kept as isolated as possible and the common logic written once.

Most of the program does not depend on Windows, but the two sides are mixed:

| File | Common logic | Windows code in the same file |
| --- | --- | --- |
| `donut.c` | All of it | None, only `windows.h` through `core.h` |
| `compat.c` | All of it | One string comparison |
| `panel.c` | Layouts, graphs, bars, text | Text conversion |
| `lang.c` | Translations, choice of language | System language, locale checks |
| `clock.c` | Grains, wind, layout | Drawing the digits with GDI, local time, date format |
| `core.c` | Settings parser, glyph table, changed-cell drawing, frame timing | Window, tray menu, registry, message loop, GDI text |
| `sysdata.c` | History, formatting, warnings, sample data | Every sensor, the thread, the diagnostics window |

`core.h` includes `windows.h`, so today no file compiles without it.

## Decision

Keep one repository with a shared C core and two thin native programs:

```
src/common/     wallpapers, layouts, settings, languages, drawing, sensor history
src/windows/    C and Win32: everything that is Windows-only today
src/macos/      Objective-C and AppKit
```

Rules:

1. `common` never includes a system header such as `windows.h` or AppKit, and has no `#ifdef` per system.
2. `common` calls the system only through `platform.h`. Each system implements that header in its own folder.
3. `windows` and `macos` never include each other's files.
4. Each program owns its event loop and calls the core to draw the next frame. AppKit needs its own loop, so the core cannot keep it.

### What each side does

**Common:** the four wallpapers, the data layouts, reading and writing settings, translations, the glyph table, copying the letters that changed, frame timing, and the history, formatting, warnings and sample data of the sensors.

**Each system:** the desktop window, the menu, starting at sign-in, detecting when to pause, drawing one letter into a bitmap, showing the finished bitmap, date formats, file locations, threads, and raw sensor values.

### How it works on macOS

- **Window:** one borderless window per screen that ignores the mouse, above the system wallpaper and below the desktop icons, on every Space. It uses public window levels.
- **Menu:** an icon in the menu bar with the same entries as on Windows. There is no Dock icon.
- **Pausing:** when the window is fully covered, when the screen is locked or asleep and, optionally, on battery.
- **Fonts:** Menlo for the text, in place of Consolas. The clock uses the system font when the one in the settings is not installed.
- **Settings:** the same `asciidesk.ini` format, stored in `~/Library/Application Support/AsciiDesk/`. Writing inside a signed app would break its signature.
- **Sensors:** CPU, cores, memory, GPU usage, network, ping, disk, battery and uptime, without administrator rights. `vram` shows the GPU's share of the unified memory.
- **Temperatures:** `gputemp` and `sensor` are hidden. macOS has no public API for them, and the private one can break with any update.
- **Version:** macOS 13 or later, needed for the current API to open an app at login.
- **Build:** a `build-macos.sh` script that only needs Apple's command line tools.

## Alternatives considered

- **`#ifdef` blocks in the current files.** The smallest change, but both systems end up mixed in every file, and a change for one can break the other.
- **A separate macOS app.** Full isolation, but wallpapers, layouts, settings and translations would be written and fixed twice.
- **Swift for the macOS side.** It works, but calling the C core needs extra bridging. Objective-C includes the C headers directly.
- **A cross-platform toolkit or a browser engine.** Neither places a window behind the desktop icons on its own, so the native code would still be needed, and the program would no longer be small.

## Consequences

**Good**

- A new wallpaper, language or fix in `common` reaches both systems.
- Someone working on one system can ignore the other's folder.
- `common` can be compiled and tried without Windows.

**Bad**

- Nearly every file moves, and `core.c` and `sysdata.c` are split. Open branches will conflict, and `git log` needs `--follow` to show the history of a moved file.
- Every change to `platform.h` has to be made on both systems.
- The macOS dashboard shows one item fewer by default, because `sensor` is hidden.
- There is no notarized download, so macOS users build the app themselves for now.

**Risks**

- **Drawing cost on Retina screens.** They have about four times the pixels. If copying letters on the CPU is too slow, only the macOS code that shows the bitmap should need to change.
- **Regressions on Windows.** The split must not change how Windows behaves. Sitting behind the icons, the tray menu, pausing and the real sensors can only be checked on a Windows PC.

## Plan

Each step is a separate pull request, and work starts once this decision is accepted.

1. Prototype the macOS desktop window: icons on top, Spaces, Retina and CPU use at 24 frames per second. If it does not work, this decision is reviewed before touching the existing code.
2. Move the files into the three folders and add `platform.h`, with no change in behavior. Compare the Windows version before and after with `--window --demo`, and check the desktop parts on a Windows PC.
3. Add the macOS program: window mode with sample data, desktop mode, menu and settings, then the sensors.
4. Update the README.
