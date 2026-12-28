#!/bin/sh
# Cross-compile from Linux. Requires MinGW-w64 (Debian/Ubuntu: apt install mingw-w64)
set -e
cd "$(dirname "$0")/src"
mkdir -p ../build
x86_64-w64-mingw32-windres fondos.rc -O coff -o ../build/fondos.res
x86_64-w64-mingw32-gcc -std=c11 -O3 -ffast-math -Wall -Wextra -s -static -municode -mwindows \
    nucleo.c donut.c reloj.c panel.c datos.c ../build/fondos.res -o ../build/fondos.exe \
    -ldwmapi -lwtsapi32 -lpdh -liphlpapi
rm ../build/fondos.res
[ -f ../build/fondos.ini ] || cp fondos.ini ../build/
echo "Done: build/fondos.exe"
