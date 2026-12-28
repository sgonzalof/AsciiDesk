#!/bin/sh
# Builds the macOS app, for Apple silicon and Intel. Requires Apple's command line tools: xcode-select --install
set -e
cd "$(dirname "$0")/src/macos"
app=../../build/AsciiDesk.app
rm -rf "$app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
clang -std=gnu11 -O3 -ffast-math -Wall -Wextra -fobjc-arc -mmacosx-version-min=13.0 -arch arm64 -arch x86_64 -I../common \
    main.m drawing.m system.m sensors.m ../common/settings.c ../common/render.c ../common/donut.c ../common/clock.c ../common/panel.c \
    ../common/sysdata.c ../common/lang.c ../common/compat.c -o "$app/Contents/MacOS/AsciiDesk" \
    -framework AppKit -framework CoreText -framework CoreVideo -framework IOKit -framework IOSurface -framework QuartzCore \
    -framework ServiceManagement -framework SystemConfiguration
cp Info.plist "$app/Contents/"
cp asciidesk.icns ../common/asciidesk.ini "$app/Contents/Resources/"
codesign --force --sign - "$app"
echo "Done: build/AsciiDesk.app"
