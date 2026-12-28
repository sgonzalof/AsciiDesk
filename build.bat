@echo off
rem Requires MinGW-w64 in PATH, for example: winget install BrechtSanders.WinLibs.POSIX.UCRT
setlocal
cd /d "%~dp0src"
if not exist ..\build mkdir ..\build
windres fondos.rc -O coff -o ..\build\fondos.res || exit /b 1
gcc -std=c11 -O3 -ffast-math -Wall -Wextra -s -static -municode -mwindows nucleo.c donut.c reloj.c panel.c datos.c ..\build\fondos.res -o ..\build\fondos.exe -ldwmapi -lwtsapi32 -lpdh -liphlpapi || exit /b 1
del ..\build\fondos.res
if not exist ..\build\fondos.ini copy fondos.ini ..\build\ >nul
echo Done: build\fondos.exe
