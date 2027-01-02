"""Creates src/asciidesk.ico from the two drawings. Needs rsvg-convert (librsvg2-bin)."""
import pathlib
import struct
import subprocess

here = pathlib.Path(__file__).parent
SIZES = 16, 20, 24, 32, 40, 48, 64, 256

images = [subprocess.run(["rsvg-convert", "-w", str(s), here / ("logo-small.svg" if s <= 32 else "logo.svg")],
                         check=True, capture_output=True).stdout for s in SIZES]
start = 6 + 16 * len(SIZES)
header = struct.pack("<3H", 0, 1, len(SIZES))
for size, png in zip(SIZES, images):
    header += struct.pack("<4B2H2I", size % 256, size % 256, 0, 0, 1, 32, len(png), start)
    start += len(png)
(here.parent / "src" / "asciidesk.ico").write_bytes(header + b"".join(images))
