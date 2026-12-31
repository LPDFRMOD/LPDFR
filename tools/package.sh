#!/usr/bin/env bash
# Makes the release zip, build/LPDFR-<version>.zip:
#   install.bat, install.ps1     the installer (tools/installer)
#   mods/LPDFR.asi
#   mods/lpdfr/lang/             the translations in lang/, when there are any
#   ViceHook/                    the official ViceHook.dll of the pinned release, unchanged, with its LICENSE and
#                                NOTICE.md (ViceHook's docs/SHIPPING.md); checked against the release's SHA-256
#   sdk/                         lpdfr.h, lpdfr.hpp and the examples, docs/SDK.md
#   README.md, LICENSE, licenses/
# Run ./build-mingw.sh first.
set -euo pipefail
cd "$(dirname "$0")/.."
VH_VERSION=0.36.0
VH_ZIP_SHA=327f61c78a29b6a2cea4ffe23f5f874ee2fd238bcc43ca085907a323a97c41f0
VH_DLL_SHA=89f57942e101234732946901a0f1a494d11836335d24a78bf91e06b7d124819a
VERSION=$(sed -n 's/^#define MOD_VERSION "\(.*\)"/\1/p' src/core.h)
OUT=build/package
CACHE=build/vicehook-$VH_VERSION

if [ ! -f "$CACHE/bin/ViceHook.dll" ]; then
  mkdir -p "$CACHE"
  curl -sSL -o "$CACHE/vh.zip" \
    "https://github.com/0x000NULL/vicehook/releases/download/v$VH_VERSION/ViceHook-$VH_VERSION-windows-x64.zip"
  echo "$VH_ZIP_SHA *$CACHE/vh.zip" | sha256sum -c -
  unzip -q -o "$CACHE/vh.zip" bin/ViceHook.dll LICENSE NOTICE.md -d "$CACHE"
fi
echo "$VH_DLL_SHA *$CACHE/bin/ViceHook.dll" | sha256sum -c -

rm -rf "$OUT"
mkdir -p "$OUT/mods" "$OUT/ViceHook" "$OUT/sdk/lpdfr" "$OUT/licenses"
cp build/LPDFR.asi "$OUT/mods/"
for tr in lang/*.tsv; do
  case "$tr" in */template.tsv|"lang/*.tsv") continue ;; esac
  mkdir -p "$OUT/mods/lpdfr/lang"
  cp "$tr" "$OUT/mods/lpdfr/lang/"
done
mkdir -p "$OUT/mods/lpdfr/cards"
cp -r cards/. "$OUT/mods/lpdfr/cards/"
cp "$CACHE/bin/ViceHook.dll" "$CACHE/LICENSE" "$CACHE/NOTICE.md" "$OUT/ViceHook/"
cp tools/installer/install.ps1 tools/installer/install.bat "$OUT/"
cp README.md LICENSE "$OUT/"
cp licenses/* "$OUT/licenses/"
cp sdk/lpdfr/lpdfr.h sdk/lpdfr/lpdfr.hpp docs/SDK.md "$OUT/sdk/lpdfr/"
for ex in sdk/lpdfr/examples/*/; do
  name=$(basename "$ex")
  mkdir -p "$OUT/sdk/lpdfr/examples/$name"
  find "$ex" -maxdepth 1 -type f -exec cp {} "$OUT/sdk/lpdfr/examples/$name/" \;
done
# The C++ example builds against ViceHook's SDK headers: those (and their licence) go with it.
mkdir -p "$OUT/sdk/vicehook"
cp -r sdk/vicehook/inc sdk/vicehook/ViceHook.def sdk/vicehook/LICENSE sdk/vicehook/NOTICE.md "$OUT/sdk/vicehook/"

ZIP="build/LPDFR-$VERSION.zip"
rm -f "$ZIP"
# Python's zipfile: forward slashes in the paths (Windows PowerShell's Compress-Archive writes backslashes, which some
# unzip tools take as part of the file name).
python - "$OUT" "$ZIP" <<'PYZIP'
import os, sys, zipfile
src, dst = sys.argv[1], sys.argv[2]
with zipfile.ZipFile(dst, "w", zipfile.ZIP_DEFLATED) as z:
    for root, _, files in os.walk(src):
        for f in sorted(files):
            full = os.path.join(root, f)
            z.write(full, os.path.relpath(full, src).replace(os.sep, "/"))
PYZIP
echo "Packed $ZIP"
