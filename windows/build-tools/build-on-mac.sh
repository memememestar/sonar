#!/bin/bash
# Rebuilds windows/SonarScopes/ (and the .zip) on a Mac by cross-compiling for Windows.
# Needs: Homebrew `mingw-w64`, `qt` (6.12.0, used for moc/qmlcachegen) and `cmake`.
# The Windows Qt kit (MinGW build, ~190 MB download) is fetched once into $WORK/qt-win.
# Usage: windows/build-tools/build-on-mac.sh [work folder, default ~/sonar-windows-build]
set -euo pipefail
QT_VER=6.12.0; QT_TAG=6120; QT_BUILD=6.12.0-0-202609280346
MIRROR=https://ftp.fau.de/qtproject/online/qtsdkrepository/windows_x86/desktop/qt6_${QT_TAG}/qt6_${QT_TAG}_mingw/qt.qt6.${QT_TAG}.win64_mingw/${QT_BUILD}
HERE="$(cd "$(dirname "$0")" && pwd)"; REPO="$(cd "$HERE/../.." && pwd)"
WORK="${1:-$HOME/sonar-windows-build}"; QTW="$WORK/qt-win"
HOST_QT="$(brew --prefix qt)"
mkdir -p "$WORK/dl"
if [ ! -f "$QTW/bin/Qt6Core.dll" ]; then
  for f in qtbase qtdeclarative qtsvg; do
    curl -fL -o "$WORK/dl/$f.7z" "$MIRROR$f-Windows-Windows_11_24H2-Mingw-Windows-Windows_11_24H2-X86_64.7z"
  done
  curl -fL -o "$WORK/dl/runtime.7z" "${MIRROR}MinGW-w64-x86_64-13.1.0-release-posix-seh-msvcrt-rt_v11-rev1-runtime.7z"
  curl -fL -o "$WORK/dl/d3d.7z" "${MIRROR}d3dcompiler_47-x64.7z"
  mkdir -p "$QTW"; for f in "$WORK"/dl/*.7z; do bsdtar xf "$f" -C "$QTW"; done
fi
build() { # <source dir> <build dir>
  cmake -S "$1" -B "$2" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE="$HERE/mingw-w64-toolchain.cmake" \
    -DCMAKE_PROJECT_INCLUDE="$HERE/cross-overrides.cmake" \
    -DCMAKE_PREFIX_PATH="$QTW" -DCMAKE_FIND_ROOT_PATH="$QTW" -DQT_HOST_PATH="$HOST_QT"
  cmake --build "$2" -j8
}
build "$REPO/approaches/01-resonance/gui" "$WORK/build/01"
build "$REPO/approaches/02-doppler/gui"   "$WORK/build/02"
build "$REPO/approaches/03-vitals"        "$WORK/build/03"
build "$REPO/approaches/04-sar/gui"       "$WORK/build/04"
rm -rf "$REPO/windows/SonarScopes" "$REPO/windows/SonarScopes-windows.zip"
python3 "$HERE/deploy.py" "$QTW" "$REPO/windows/SonarScopes" \
  "$WORK/build/01/ResonanceScope.exe" "$WORK/build/02/DopplerScope.exe" \
  "$WORK/build/03/VitalScope.exe" "$WORK/build/04/SARScope.exe"
(cd "$REPO/windows" && zip -qr -X SonarScopes-windows.zip SonarScopes -x '*.DS_Store')
echo "Done: $REPO/windows/SonarScopes and SonarScopes-windows.zip"
