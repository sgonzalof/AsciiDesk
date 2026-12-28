# AsciiDesk

**Animated ASCII wallpapers for Windows and macOS, with a live system monitor built in.**

AsciiDesk draws moving text art behind your desktop icons: a clock made of sand, CPU, GPU, memory and network graphs, or a spinning 3D donut. It is a small native program on each system, with no browser engine and no background services.

![Full-screen dashboard with clock and system data](docs/dashboard.png)
<sub>The full-screen dashboard, shown with sample data.</sub>

## Features

- **Native and light.** One small program that uses the Windows or macOS APIs directly.
- **Stays out of the way.** Drawing stops when a window covers the desktop, when the session is locked and, optionally, on battery.
- **Live system data.** CPU, cores, memory, GPU, temperatures, network, ping, disk, battery and uptime.
- **Your layout.** Choose which data to show, where, in which color, and as a graph, line, bar, number or text.
- **Instant settings.** Edit a text file, save it, and the wallpaper updates.
- **No administrator rights.** No drivers or system extensions are installed.
- **Seven languages.** The date and the labels on the wallpaper can be in English, Spanish, French, German, Italian, Portuguese or Catalan.
- **Multi-monitor.** Runs on every screen or only on the primary one.

## Wallpapers

| Name | Menu entry | Description |
| --- | --- | --- |
| `dashboard` | Dashboard | Clock in the center of the screen, data around it |
| `column` | Data column | Clock and data in one column; the rest of the desktop stays clear |
| `clock` | Clock | Clock whose digits crumble and re-form every minute |
| `donut` | Donut | Spinning 3D donut |

| Column | Clock | Donut |
| --- | --- | --- |
| ![Column](docs/column.png) | ![Clock](docs/clock.png) | ![Donut](docs/donut.png) |

## Getting started

You need 64-bit Windows 10 or 11, or macOS 13 or later. There is no installer yet, so build the program first.

### Build for macOS

1. Install Apple's command line tools with `xcode-select --install`.
2. Run `./build-macos.sh`.

The app is created in `build/`, for Apple silicon and Intel. Move `AsciiDesk.app` to your Applications folder.

### Build for Windows, on Windows

1. Install MinGW-w64, for example with `winget install BrechtSanders.WinLibs.POSIX.UCRT`, then open a new terminal.
2. Run `build.bat`.

The program and its settings file are created in `build\`.

### Build for Windows, on Linux or macOS

```sh
sudo apt install mingw-w64    # on macOS: brew install mingw-w64
./build.sh
```

### Run

Open `build\asciidesk.exe` on Windows, or `AsciiDesk.app` on macOS. An icon appears next to the Windows clock or in the macOS menu bar; click it to open the menu:

| Menu entry | What it does |
| --- | --- |
| Donut, Clock, Data column, Dashboard | Switch wallpaper; your choice is remembered |
| Pause / Resume | Stop or continue the animation |
| Wallpaper language | Language of the date and labels |
| Settings... | Open the settings file |
| Sensor diagnostics... | Show what each sensor on your computer reports |
| Start with Windows / Open at login | Launch it when you sign in |
| Quit | Close the program and restore your desktop |

Command-line options:

```
asciidesk.exe dashboard                    start with a given wallpaper
asciidesk.exe --window dashboard           open it in a normal window
asciidesk.exe --window dashboard --demo    use sample data
```

On macOS, use `AsciiDesk.app/Contents/MacOS/AsciiDesk` with the same options.

## Settings

All settings live in `asciidesk.ini`, with a comment in English on nearly every line. On Windows it is next to the program; on macOS, in `~/Library/Application Support/AsciiDesk/`, created the first time you open *Settings...*. Save the file and the changes are applied at once. If you delete it, *Settings...* creates a new one with the default values.

### Language

Choose it in the menu, under *Wallpaper language*, or in the settings file:

```ini
[general]
language = auto
```

`auto` follows the system. The other values are `en`, `es`, `fr`, `de`, `it`, `pt` and `ca`. Add a region to change the date format: `en` shows *December 28*, and `en-GB` shows *28 December*. This only affects the text on the wallpaper; the menu and the settings are always in English.

### Choosing what to show

Each list contains entries written as `item:style`, separated by commas:

```ini
[dashboard]
left = cpu:graph, gpu:graph, ram:graph
right = download:graph, upload:graph, ping:text, sensor:line
bottom = cores:cores, disk:bar, battery:bar
```

`[dashboard]` has three lists: `left`, `right` and `bottom`. `[column]` has one, `items`.

| Item | Shows | Default style |
| --- | --- | --- |
| `cpu` | CPU usage, processes and threads | `graph` |
| `cores` | Usage of each core | `cores` |
| `ram` | Memory in use | `bar` |
| `gpu` | GPU usage, plus its temperature when available | `graph` |
| `vram` | Video memory in use; on macOS, the memory the GPU is using out of the total | `bar` |
| `gputemp` | GPU temperature (Windows only) | `line` |
| `sensor` | The PC's general thermal sensor (Windows only) | `line` |
| `download` | Download speed | `graph` |
| `upload` | Upload speed | `graph` |
| `ping` | Network latency | `line` |
| `disk` | Disk space in use | `bar` |
| `battery` | Battery level and time left | `bar` |
| `uptime` | Time since the PC was started | `text` |

| Style | Looks like |
| --- | --- |
| `graph` | Filled history graph |
| `line` | Line history graph |
| `bar` | Horizontal bar |
| `number` | Large number, with a small graph if there is room |
| `text` | One line of text |
| `cores` | One vertical bar per core; only for `cores` |

`uptime` supports only `text` and `number`. Every other item supports all styles except `cores`.

### Spacing

`[column]` and `[dashboard]` have a setting for the space between elements, counted in empty rows:

| Setting | Space |
| --- | --- |
| `secondsGap` | Between the clock digits and the seconds line |
| `dateGap` | Between the seconds line and the date |
| `clockGap` | Below the clock |
| `itemGap` | Below each graph or large number |
| `barGap` | Below each bar or line of text |
| `sideGap` | Between the side panels and the center, in columns; only in `[dashboard]` |
| `bottomGap` | Between the bottom items, in columns; only in `[dashboard]` |

`topMargin`, `bottomMargin` and `margin` set the distance to the edges of the screen.

### Colors and warnings

The `[data]` section sets the data colors, the refresh interval and the warning limits. For example, `warnTemp = 80` switches temperatures to the warning color at 80 °C. The clock digits take their colors and typeface from `[clock]`.

## Troubleshooting

**Something I added is not shown.** Data your computer does not provide is hidden. Open *Sensor diagnostics...* to see what each sensor answers. If there is not enough room, the last items in the list are dropped.

**There is no GPU temperature.** Many integrated GPUs do not report it to Windows. Try `sensor` instead.

**Why is there no CPU temperature?** Windows does not offer a reliable way to read it without installing a privileged driver, and AsciiDesk does not install drivers. `sensor` may be a useful approximation, but Windows does not say which part of the PC it measures.

**There are no temperatures on macOS.** macOS has no public way for apps to read them, so `gputemp` and `sensor` are hidden.

**The wallpaper is not visible.** Run the program with `--window` to check that it works in a normal window.

## Privacy

AsciiDesk collects nothing and has no telemetry. Its only network traffic is a ping to `1.1.1.1` (Cloudflare) every 5 seconds while a data wallpaper is running. Change the address, or turn it off with `ping = ""` in `[data]`.

## Uninstall

**Windows:** turn off *Start with Windows*, choose *Quit* and delete the folder. The last wallpaper used is stored in the registry under `HKEY_CURRENT_USER\Software\AsciiDesk`, which you can also delete.

**macOS:** turn off *Open at login*, choose *Quit* and delete the app and `~/Library/Application Support/AsciiDesk/`. To forget the last wallpaper used, run `defaults delete io.github.sgonzalof.AsciiDesk`.

## Project structure

The wallpapers and everything that does not depend on the system are written once, in `src/common`. Each system has its own folder, and the two never use each other's files. [The design document](docs/system-design.pdf) explains it with diagrams, and [this decision](docs/adr/0001-macos-port.md) explains why.

| File | Purpose |
| --- | --- |
| `src/common/donut.c` | Donut |
| `src/common/clock.c` | Sand clock, also used by the data layouts |
| `src/common/panel.c` | Data layouts: pieces, placement and drawing |
| `src/common/render.c` | Turns letters into pixels, copying only what changed, and keeps the frame rate |
| `src/common/settings.c` | Reads and changes the settings; list of wallpapers |
| `src/common/sysdata.c`, `sysdata.h` | Texts, history and warnings of the system data, on a separate thread |
| `src/common/lang.c` | Texts of the wallpapers in each language |
| `src/common/compat.c` | Reads settings files from the first versions, which had Spanish names |
| `src/common/core.h` | What the wallpapers share |
| `src/common/platform.h` | Everything the common code asks of the system |
| `src/common/app.h` | What the common code offers to the program of each system |
| `src/common/asciidesk.ini` | Default settings, also embedded in the program |
| `src/windows/`, `src/macos/` | The program of each system: `main` has the window, menu and pausing; `drawing`, `system` and `sensors` implement `platform.h` |

**Add a wallpaper:** create a `.c` file in `src/common` that fills in a `Wallpaper` structure (see `core.h`), add it to the `WALLPAPERS` list in `settings.c`, and include the file in `build.bat`, `build.sh` and `build-macos.sh`.

**Add a language:** in `lang.c`, add a row to `LANGUAGES`, a column to `TEXT`, and update `N_LANGUAGES`.

**Support another system:** create its folder and implement `platform.h`. Its program calls `app.h` to draw each frame.
