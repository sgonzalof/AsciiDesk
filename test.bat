@echo off
rem Builds the tests and runs them. Same requirements as build.bat
setlocal
cd /d "%~dp0"
if not exist build\test mkdir build\test
windres -Isrc src/asciidesk.rc -O coff -o build/test/asciidesk.res || exit /b 1
gcc -std=c11 -O2 -ffast-math -Wall -Wextra -Isrc -static tests/main.c tests/test_settings.c tests/test_panel.c tests/test_lang.c tests/test_cover.c tests/test_donut.c tests/test_rain.c tests/test_sysdata.c src/cover.c src/donut.c src/clock.c src/theme.c src/rain.c src/compat.c build/test/asciidesk.res -o build/test/test.exe -lgdi32 -ldwmapi -lwtsapi32 -lpdh -liphlpapi || exit /b 1
build\test\test.exe
