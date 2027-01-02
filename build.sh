#!/bin/sh
# Cross-compile from Linux. Requires MinGW-w64 (Debian/Ubuntu: apt install mingw-w64)
set -e
cd "$(dirname "$0")/src"
mkdir -p ../build
x86_64-w64-mingw32-windres asciidesk.rc -O coff -o ../build/asciidesk.res
x86_64-w64-mingw32-gcc -std=c11 -O3 -ffast-math -Wall -Wextra ${CFLAGS:-} -s -static -municode -mwindows \
    core.c cover.c donut.c clock.c panel.c sysdata.c lang.c theme.c rain.c compat.c ../build/asciidesk.res -o ../build/asciidesk.exe \
    -ldwmapi -lwtsapi32 -lpdh -liphlpapi
rm ../build/asciidesk.res
[ -f ../build/asciidesk.ini ] || cp asciidesk.ini ../build/
echo "Done: build/asciidesk.exe"
