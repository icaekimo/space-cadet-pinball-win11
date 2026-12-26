#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

mkdir -p dist build

echo "[1/3] Compiling Windows resources (icon + Win11 HiDPI manifest)..."
x86_64-w64-mingw32-windres src/resource.rc -O coff -o build/resource.o

echo "[2/3] Cross-compiling SpaceCadetPinball.exe (x86_64 Windows 11 native, zero DLL deps)..."
x86_64-w64-mingw32-g++ -std=c++17 -O2 -Wall -Wextra -Wno-unused-parameter \
    -DUNICODE -D_UNICODE \
    src/main.cpp src/physics.cpp src/renderer.cpp src/audio.cpp build/resource.o \
    -o dist/SpaceCadetPinball.exe \
    -mwindows -municode \
    -static -static-libgcc -static-libstdc++ \
    -lgdiplus -lgdi32 -luser32 -lwinmm -lshell32 -lole32

echo "[3/3] Stripping debug symbols for clean release executable..."
x86_64-w64-mingw32-strip dist/SpaceCadetPinball.exe

echo "Build complete: $SCRIPT_DIR/dist/SpaceCadetPinball.exe"
ls -lh dist/SpaceCadetPinball.exe
