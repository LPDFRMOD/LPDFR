#!/usr/bin/env bash
# LPDFR - builds build/LPDFR.asi with MinGW-w64 GCC (MSYS2: pacman -S mingw-w64-x86_64-gcc).
# ViceHook's API is plain C, so a GCC build links against ViceHook.dll like an MSVC one.
set -euo pipefail
cd "$(dirname "$0")"
if [ -d /c/msys64/mingw64/bin ]; then export PATH=/c/msys64/mingw64/bin:$PATH; fi
SDK=sdk/vicehook
mkdir -p build
dlltool -d "$SDK/ViceHook.def" -l build/libViceHook.a -D ViceHook.dll
echo "Building LPDFR.asi..."
g++ -std=c++17 -O2 -Wall -Wno-unused-function -Wno-missing-braces -Wno-class-memaccess -shared -static -static-libgcc -static-libstdc++ \
  -D_CRT_SECURE_NO_WARNINGS -I"$SDK/inc" -Isrc src/*.cpp -Lbuild -lViceHook -luser32 -lwinmm -lole32 -lwinhttp -lshell32 -o build/LPDFR.asi
echo "Built build/LPDFR.asi"
