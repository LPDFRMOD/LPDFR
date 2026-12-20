#!/usr/bin/env bash
# Makes the release zip, build/LPDFR-<version>.zip:
#   install.bat, install.ps1     the installer (tools/installer)
#   mods/LPDFR.asi
#   ViceHook/                    the official ViceHook.dll of the pinned release, unchanged, with its LICENSE and
#                                NOTICE.md (ViceHook's docs/SHIPPING.md); checked against the release's SHA-256
#   sdk/                         lpdfr.h, lpdfr.hpp and the examples, docs/SDK.md
#   README.md, LICENSE, licenses/
# Run ./build-mingw.sh first.
set -euo pipefail
cd "$(dirname "$0")/.."
VH_VERSION=0.27.1
VH_ZIP_SHA=37d386ba9ffe739c5cccdfa72eb494ab686b62d46a0b8bbb6450a3e4cd57e15d
VH_DLL_SHA=a14609433e11a1ed94643b05dbdca4d6532ffb1a6c8bb3133f79d75ada842acf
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
# The sample plugin, built, so players can try it: copy it into mods\lpdfr\plugins.
bash sdk/lpdfr/examples/sample-plugin/build.sh >/dev/null
cp sdk/lpdfr/examples/sample-plugin/build/SamplePlugin.dll "$OUT/sdk/lpdfr/examples/sample-plugin/"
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
