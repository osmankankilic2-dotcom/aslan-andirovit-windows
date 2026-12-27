#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$ROOT_DIR"

mkdir -p vendor build

if [ ! -f vendor/platform-tools/adb.exe ]; then
    if [ ! -f platform-tools-windows.zip ]; then
        echo "Downloading official Android SDK Platform-Tools for Windows..."
        curl -fL "https://dl.google.com/android/repository/platform-tools-latest-windows.zip" -o platform-tools-windows.zip
    fi
    unzip -oq platform-tools-windows.zip \
        "platform-tools/adb.exe" \
        "platform-tools/AdbWinApi.dll" \
        "platform-tools/AdbWinUsbApi.dll" \
        -d vendor
fi

if [ -d assets ] && compgen -G "assets/*.png" > /dev/null; then
    python3 scripts/prepare_logo.py
fi

(
    cd src
    x86_64-w64-mingw32-windres resources.rc -O coff -o ../build/resources.o
)

CXX_BIN="$(command -v x86_64-w64-mingw32-g++-posix || command -v x86_64-w64-mingw32-g++)"
"$CXX_BIN" \
    -O2 -std=c++17 -municode -mwindows \
    -static -static-libgcc -static-libstdc++ \
    src/main.cpp build/resources.o \
    -o "aslanandırovit.exe" \
    -lcomctl32 -lshell32 -lole32 -loleaut32 -loleacc -luuid -lgdiplus -lgdi32 -luser32 -lkernel32

echo "Build complete: $ROOT_DIR/aslanandırovit.exe"
ls -lh "$ROOT_DIR/aslanandırovit.exe"
