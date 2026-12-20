#!/usr/bin/env bash
# Builds ExamplePlugin.dll (for mods\lpdfr\plugins) with MinGW-w64 GCC (MSYS2: pacman -S mingw-w64-x86_64-gcc), against the ViceHook SDK in
# LPDFR's repository (sdk/vicehook). MSVC works too: compile example.cpp as a DLL and link ViceHook.lib.
set -euo pipefail
cd "$(dirname "$0")"
if [ -d /c/msys64/mingw64/bin ]; then export PATH=/c/msys64/mingw64/bin:$PATH; fi
VH=../../../vicehook
mkdir -p build
dlltool -d "$VH/ViceHook.def" -l build/libViceHook.a -D ViceHook.dll
g++ -std=c++17 -O2 -Wall -Wno-class-memaccess -shared -static -static-libgcc -static-libstdc++ -I"$VH/inc" example.cpp \
  -Lbuild -lViceHook -o build/ExamplePlugin.dll
echo "Built build/ExamplePlugin.dll"
