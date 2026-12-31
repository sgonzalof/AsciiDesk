# AsciiDesk

**Animated ASCII wallpapers for Windows, with a live system monitor built in.**

AsciiDesk draws moving text art behind your desktop icons: a clock made of sand, CPU, GPU, memory and network graphs, or a spinning 3D donut. It is a single native program written in C, with no browser engine and no background services.

![Full-screen dashboard with clock and system data](docs/dashboard.png)
<sub>The full-screen dashboard, shown with sample data.</sub>

## Features

- **Native and light.** One small executable that uses the Windows API directly.
- **Stays out of the way.** Drawing stops when your windows cover the desktop, one or several together, when the session is locked and, optionally, on battery.
- **Live system data.** CPU, cores, memory, GPU, temperatures, network, ping, disk, battery and uptime. Only what you show is read.
- **Your layout.** Choose which data to show, where, in which color, and as a graph, line, bar, number or text.
- **Instant settings.** Edit a text file, save it, and the wallpaper updates.
- **No administrator rights.** No drivers are installed.
- **English and Spanish.** The date and the labels on the wallpaper can be in either language.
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

You need 64-bit Windows 10 or 11.

### Install

Download one of these from [Releases](https://github.com/sgonzalof/AsciiDesk/releases):

- **`AsciiDesk-<version>-setup.exe`** installs it for your user, without administrator rights. Installing a new version keeps your settings.
- **`AsciiDesk-<version>-portable.zip`** needs no installation: extract it and open `asciidesk.exe`.

The files are not digitally signed, so Windows may show a SmartScreen warning. `SHA256SUMS.txt` lets you check that a download is intact. If there is no release yet, build the program as explained in [Development](#development).

### Run

Open AsciiDesk. An icon appears next to the Windows clock; click it to open the menu:

| Menu entry | What it does |
| --- | --- |
| Donut, Clock, Data column, Dashboard | Switch wallpaper; your choice is remembered |
| Pause / Resume | Stop or continue the animation |
| Wallpaper language | Language of the date and labels |
| Settings... | Open the settings file |
| Diagnostics... | Show the mistakes in your settings and what each sensor on your PC reports |
| Start with Windows | Launch it when you sign in |
| Quit | Close the program and restore your desktop |

Command-line options:

```
asciidesk.exe dashboard                    start with a given wallpaper
asciidesk.exe --window dashboard           open it in a normal window
asciidesk.exe --window dashboard --demo    use sample data
```

## Settings

All settings live in `asciidesk.ini`, next to the program, with a comment in English on nearly every line. Save the file and the changes are applied at once. If you delete it, AsciiDesk goes back to the default values, and *Settings...* creates a new file.

If something in the file is wrong, the top of the wallpaper tells you which line to check until you fix it. AsciiDesk also sends a notification, and *Diagnostics...* lists every mistake.

### Language

Choose it in the menu, under *Wallpaper language*, or in the settings file:

```ini
[general]
language = auto
```

`auto` follows Windows, and uses English if Windows is in another language. The other values are `en` and `es`. Add a region to change the date format: `en` shows *December 28*, and `en-GB` shows *28 December*. This only affects the text on the wallpaper; the menu and the settings are always in English.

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
| `vram` | Video memory in use | `bar` |
| `gputemp` | GPU temperature | `line` |
| `sensor` | The PC's general thermal sensor | `line` |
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

**Something I added is not shown.** Data your PC does not provide is hidden. Open *Diagnostics...* to see what each sensor answers. If there is not enough room, the last items in the list are dropped.

**An item shows `--`.** Its sensor has stopped answering. The value comes back when the sensor does.

**There is no GPU temperature.** Many integrated GPUs do not report it to Windows. Try `sensor` instead.

**Why is there no CPU temperature?** Windows does not offer a reliable way to read it without installing a privileged driver, and AsciiDesk does not install drivers. `sensor` may be a useful approximation, but Windows does not say which part of the PC it measures.

**The wallpaper is not visible.** Run `asciidesk.exe --window` to check that it works in a normal window.

## Privacy

AsciiDesk collects nothing and has no telemetry. Its only network traffic is a ping to `1.1.1.1` (Cloudflare) every 5 seconds at most, and only while `ping` or `download` is on the wallpaper. Change the address, or turn it off with `ping = ""` in `[data]`.

## Uninstall

- **Installer:** use *Settings > Apps* in Windows. It asks whether to delete your settings too.
- **Portable:** turn off *Start with Windows*, choose *Quit* and delete the folder. The last wallpaper used is stored in the registry under `HKEY_CURRENT_USER\Software\AsciiDesk`, which you can also delete.

## Development

**On Windows:** install MinGW-w64, for example with `winget install BrechtSanders.WinLibs.POSIX.UCRT`, and open a new terminal. `build.bat` creates the program in `build\`, and `test.bat` runs the tests.

**On Linux:**

```sh
sudo apt install mingw-w64 wine nsis zip
./build.sh      # the program, in build/
./test.sh       # the tests, with Wine
./package.sh    # the zip and the installer, in dist/
```

Every pull request is built and tested on GitHub, including installing and running the program on Windows.

**To release a version:** change it in `src/version.h`, merge, and push a tag such as `v1.0.0`. GitHub prepares a draft release for you to review and publish.

## Project structure

| File | Purpose |
| --- | --- |
| `src/core.c`, `core.h` | Desktop window, menu, settings, pausing and text drawing |
| `src/cover.c`, `cover.h` | Works out whether windows cover the wallpaper |
| `src/donut.c` | Donut |
| `src/clock.c` | Sand clock, also used by the data layouts |
| `src/panel.c` | Data layouts: pieces, placement and drawing |
| `src/sysdata.c`, `sysdata.h` | Reads system data on a separate thread |
| `src/lang.c` | Texts of the wallpapers in each language |
| `src/compat.c` | Reads settings files from the first versions, which had Spanish names |
| `src/asciidesk.ini` | Default settings, also embedded in the program |
| `src/version.h` | Version number |
| `tests/` | Tests for the settings, layouts, translations, donut and covered area |
| `installer/asciidesk.nsi` | Installer |

**Add a wallpaper:** create a `.c` file that fills in a `Wallpaper` structure (see `core.h`), add it to the `WALLPAPERS` list in `core.c`, and include the file in `build.bat`, `build.sh`, `test.bat` and `test.sh`.

**Add a language:** in `lang.c`, add a row to `LANGUAGES`, a column to `TEXT`, and update `N_LANGUAGES`. Then add it to the message in `assign`, in `core.c`.

## License

[MIT](LICENSE)
