#!/bin/sh
# Cross-compile the Windows version. Requires MinGW-w64 (Debian/Ubuntu: apt install mingw-w64; macOS: brew install mingw-w64)
set -e
cd "$(dirname "$0")/src/windows"
mkdir -p ../../build
x86_64-w64-mingw32-windres asciidesk.rc -O coff -o ../../build/asciidesk.res
x86_64-w64-mingw32-gcc -std=c11 -O3 -ffast-math -Wall -Wextra -s -static -municode -mwindows -I../common \
    main.c drawing.c system.c sensors.c ../common/settings.c ../common/render.c ../common/donut.c ../common/clock.c ../common/panel.c ../common/sysdata.c ../common/lang.c ../common/compat.c ../../build/asciidesk.res -o ../../build/asciidesk.exe \
    -ldwmapi -lwtsapi32 -lpdh -liphlpapi
rm ../../build/asciidesk.res
[ -f ../../build/asciidesk.ini ] || cp ../common/asciidesk.ini ../../build/
echo "Done: build/asciidesk.exe"
