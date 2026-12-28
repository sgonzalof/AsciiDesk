@echo off
rem Requires MinGW-w64 in PATH, for example: winget install BrechtSanders.WinLibs.POSIX.UCRT
setlocal
cd /d "%~dp0src\windows"
if not exist ..\..\build mkdir ..\..\build
windres asciidesk.rc -O coff -o ..\..\build\asciidesk.res || exit /b 1
gcc -std=c11 -O3 -ffast-math -Wall -Wextra -s -static -municode -mwindows -I..\common main.c drawing.c system.c sensors.c ..\common\settings.c ..\common\render.c ..\common\donut.c ..\common\clock.c ..\common\panel.c ..\common\sysdata.c ..\common\lang.c ..\common\compat.c ..\..\build\asciidesk.res -o ..\..\build\asciidesk.exe -ldwmapi -lwtsapi32 -lpdh -liphlpapi || exit /b 1
del ..\..\build\asciidesk.res
if not exist ..\..\build\asciidesk.ini copy ..\common\asciidesk.ini ..\..\build\ >nul
echo Done: build\asciidesk.exe
