#!/bin/sh
# Builds the tests on Linux and runs them with Wine
set -e
cd "$(dirname "$0")"
mkdir -p build/test
x86_64-w64-mingw32-windres -Isrc src/asciidesk.rc -O coff -o build/test/asciidesk.res
x86_64-w64-mingw32-gcc -std=c11 -O2 -ffast-math -Wall -Wextra -Isrc -static tests/main.c tests/test_settings.c tests/test_panel.c \
    tests/test_lang.c tests/test_cover.c tests/test_donut.c tests/test_rain.c tests/test_sysdata.c src/cover.c src/donut.c src/clock.c src/theme.c src/rain.c src/compat.c \
    build/test/asciidesk.res -o build/test/test.exe -lgdi32 -ldwmapi -lwtsapi32 -lpdh -liphlpapi
"${WINE:-wine}" build/test/test.exe
