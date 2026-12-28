# AsciiDesk

**Animated ASCII wallpapers for Windows, with a live system monitor built in.**

AsciiDesk draws moving text art behind your desktop icons: a clock made of sand, CPU, GPU, memory and network graphs, or a spinning 3D donut. It is a single native program written in C, with no browser engine and no background services.

![Full-screen dashboard with clock and system data](docs/cabina.png)
<sub>The full-screen dashboard, shown with sample data.</sub>

## Features

- **Native and light.** One small executable that uses the Windows API directly.
- **Stays out of the way.** Drawing stops when a window covers the desktop, when the session is locked and, optionally, on battery.
- **Live system data.** CPU, cores, memory, GPU, temperatures, network, ping, disk, battery and uptime.
- **Your layout.** Choose which data to show, where, in which color, and as a graph, line, bar, number or text.
- **Instant settings.** Edit a text file, save it, and the wallpaper updates.
- **No administrator rights.** No drivers are installed.
- **Multi-monitor.** Runs on every screen or only on the primary one.

## Wallpapers

| Name | Menu entry | Description |
| --- | --- | --- |
| `cabina` | Reloj con datos: cabina | Full-screen dashboard: clock in the center, data around it |
| `columna` | Reloj con datos: columna | Clock and data in one column; the rest of the desktop stays clear |
| `reloj` | Reloj | Clock whose digits crumble and re-form every minute |
| `donut` | Donut | Spinning 3D donut |

| Column | Clock | Donut |
| --- | --- | --- |
| ![Column](docs/columna.png) | ![Clock](docs/reloj.png) | ![Donut](docs/donut.png) |

> The menu, the on-screen labels and the setting names are currently in Spanish. This guide gives the English meaning of each one.

## Getting started

You need 64-bit Windows 10 or 11. There is no installer yet, so build the program first.

### Build on Windows

1. Install MinGW-w64, for example with `winget install BrechtSanders.WinLibs.POSIX.UCRT`, then open a new terminal.
2. Run `build.bat`.

The program and its settings file are created in `build\`.

### Build on Linux

```sh
sudo apt install mingw-w64
./build.sh
```

### Run

Open `build\fondos.exe`. An icon appears next to the Windows clock; click it to open the menu:

| Menu entry | What it does |
| --- | --- |
| *Wallpaper names* | Switch wallpaper; your choice is remembered |
| Pausar / Continuar | Pause / resume |
| Cambiar ajustes... | Open the settings file |
| Diagnóstico de sensores... | Show what each sensor on your PC reports |
| Iniciar con Windows | Start with Windows |
| Salir | Quit |

Command-line options:

```
fondos.exe cabina               start with a given wallpaper
fondos.exe --ventana cabina     open it in a normal window
fondos.exe --ventana cabina --demo    use sample data
```

## Settings

All settings live in `fondos.ini`, next to the program, with a comment in English on nearly every line. Save the file and the changes are applied at once. If you delete it, *Cambiar ajustes...* creates a new one with the default values.

### Choosing what to show

Each list contains items written as `data:style`, separated by commas:

```ini
[cabina]
izquierda = cpu:grafica, gpu:grafica, ram:grafica
derecha = bajada:grafica, subida:grafica, ping:texto, sensor:linea
abajo = nucleos:nucleos, disco:barra, bateria:barra
```

`[cabina]` has three lists: `izquierda` (left), `derecha` (right) and `abajo` (bottom). `[columna]` has one, `piezas` (pieces).

| Data | Shows | Default style |
| --- | --- | --- |
| `cpu` | CPU usage, processes and threads | `grafica` |
| `nucleos` | Usage of each core | `nucleos` |
| `ram` | Memory in use | `barra` |
| `gpu` | GPU usage, plus its temperature when available | `grafica` |
| `vram` | Video memory in use | `barra` |
| `tempgpu` | GPU temperature | `linea` |
| `sensor` | The PC's general thermal sensor | `linea` |
| `bajada` | Download speed | `grafica` |
| `subida` | Upload speed | `grafica` |
| `ping` | Network latency | `linea` |
| `disco` | Disk space in use | `barra` |
| `bateria` | Battery level and time left | `barra` |
| `encendido` | Time since the PC was started | `texto` |

| Style | Looks like |
| --- | --- |
| `grafica` | Filled history graph |
| `linea` | Line history graph |
| `barra` | Horizontal bar |
| `cifra` | Large number, with a small graph if there is room |
| `texto` | One line of text |
| `nucleos` | One vertical bar per core; only for `nucleos` |

`encendido` supports only `texto` and `cifra`. Every other item supports all styles except `nucleos`.

### Colors and warnings

The `[datos]` section sets the data colors, the refresh interval and the warning limits. For example, `avisoTemp = 80` switches temperatures to the warning color at 80 °C. The clock digits take their colors and typeface from `[reloj]`.

## Troubleshooting

**Something I added is not shown.** Data your PC does not provide is hidden. Open *Diagnóstico de sensores...* to see what each sensor answers. If there is not enough room, the last items in the list are dropped.

**There is no GPU temperature.** Many integrated GPUs do not report it to Windows. Try `sensor` instead.

**Why is there no CPU temperature?** Windows does not offer a reliable way to read it without installing a privileged driver, and AsciiDesk does not install drivers. `sensor` may be a useful approximation, but Windows does not say which part of the PC it measures.

**The wallpaper is not visible.** Run `fondos.exe --ventana` to check that it works in a normal window.

## Privacy

AsciiDesk collects nothing and has no telemetry. Its only network traffic is a ping to `1.1.1.1` (Cloudflare) every 5 seconds while a data wallpaper is running. Change the address, or turn it off with `ping = ""` in `[datos]`.

## Uninstall

Turn off *Iniciar con Windows*, choose *Salir* and delete the folder. The last wallpaper used is stored in the registry under `HKEY_CURRENT_USER\Software\ASCII-WP`, which you can also delete.

## Project structure

| File | Purpose |
| --- | --- |
| `src/nucleo.c`, `nucleo.h` | Core: desktop window, menu, settings, pausing and text drawing |
| `src/donut.c` | Donut |
| `src/reloj.c` | Sand clock, also used by the data layouts |
| `src/panel.c` | Data layouts: pieces, placement and drawing |
| `src/datos.c`, `datos.h` | Reads system data on a separate thread |
| `src/fondos.ini` | Default settings, also embedded in the program |

To add a wallpaper, create a `.c` file that fills in a `Fondo` structure (see `nucleo.h`), add it to the `FONDOS` list in `nucleo.c`, and include the file in `build.bat` and `build.sh`.
