#!/bin/sh
# Builds what is published: a zip and an installer, in dist/. Requires zip and NSIS (apt install zip nsis)
set -e
cd "$(dirname "$0")"
VERSION=$(sed -n 's/^#define VERSION "\(.*\)"/\1/p' src/version.h)
./build.sh
rm -rf dist
mkdir -p dist/AsciiDesk
cp build/asciidesk.exe src/asciidesk.ini dist/AsciiDesk/
cp LICENSE dist/AsciiDesk/LICENSE.txt
(cd dist && zip -qr "AsciiDesk-$VERSION-portable.zip" AsciiDesk && rm -r AsciiDesk)
makensis -V2 -WX "-DVERSION=$VERSION" "-DOUTPUT=../dist/AsciiDesk-$VERSION-setup.exe" installer/asciidesk.nsi
(cd dist && sha256sum ./*.zip ./*.exe | sed 's|\./||' > SHA256SUMS.txt)
ls -l dist
