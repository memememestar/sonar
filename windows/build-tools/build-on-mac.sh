#!/bin/bash
# Rebuilds windows/EchoPulse-windows.zip on a Mac (no Windows needed).
# Needs Homebrew `openjdk` (any version 17+) and `mingw-w64`.
# Bundles the official Eclipse Temurin 17 Java runtime for Windows, so friends need no Java installed.
set -euo pipefail
JRE_URL='https://github.com/adoptium/temurin17-binaries/releases/download/jdk-17.0.21.1%2B2/OpenJDK17U-jre_x64_windows_hotspot_17.0.21.1_2.zip'
JRE_SHA=739d8f2fd286dc2736d55cc8c9260980baefd275ad48cda242335bb0f08e0795
HERE="$(cd "$(dirname "$0")" && pwd)"; REPO="$(cd "$HERE/../.." && pwd)"
WORK="${1:-$HOME/echopulse-windows-build}"; J="$(brew --prefix openjdk)/bin"
mkdir -p "$WORK"; cd "$WORK"
if [ ! -d jre ]; then
  curl -fL -o jre-win.zip "$JRE_URL"
  echo "$JRE_SHA  jre-win.zip" | shasum -a 256 -c -
  mkdir jre && bsdtar xf jre-win.zip -C jre
fi
rm -rf classes out && mkdir -p classes out/EchoPulse/app
"$J/javac" --release 17 -encoding UTF-8 -d classes $(find "$REPO/desktop/src/main/java" -name '*.java')
printf 'Main-Class: com.echopulse.desktop.EchoPulseDesktopApp\n' > manifest.txt
"$J/jar" cfm out/EchoPulse/app/EchoPulseDesktop.jar manifest.txt -C classes .
x86_64-w64-mingw32-gcc -municode -mwindows -O2 -static "$HERE/echopulse-launcher.c" -o out/EchoPulse/EchoPulse.exe
cp -R jre/*-jre out/EchoPulse/runtime
(cd out && zip -qr -X "$REPO/windows/EchoPulse-windows.zip.new" EchoPulse -x '*.DS_Store')
mv "$REPO/windows/EchoPulse-windows.zip.new" "$REPO/windows/EchoPulse-windows.zip"
echo "Done: $REPO/windows/EchoPulse-windows.zip"
