#!/usr/bin/env bash
# Usage: scripts/package.sh <MicChain.app> <version|vX.Y.Z> <arm64|x86_64> [outdir]
# Ad-hoc signs the bundle (deep), checks version + arch, zips to <outdir>/MicChain-<version>-macOS-<arch>.zip
set -euo pipefail
app="${1:?app path}"; ver="${2:?version}"; arch="${3:?arch}"; out="${4:-.}"
ver="${ver#v}"
mkdir -p "$out"

plist_ver=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$app/Contents/Info.plist")
if [[ "$plist_ver" != "$ver" ]]; then
    echo "error: Info.plist CFBundleShortVersionString=$plist_ver, expected $ver" >&2; exit 1
fi
for bin in "$app/Contents/MacOS/MicChain" "$app/Contents/MacOS/micchain_scanner"; do
    [[ -f "$bin" ]] || { echo "error: missing $bin" >&2; exit 1; }
    lipo "$bin" -verify_arch "$arch" || { echo "error: $bin is not $arch ($(lipo -archs "$bin"))" >&2; exit 1; }
done

codesign --force --deep -s - "$app"
codesign --verify --deep --strict --verbose=2 "$app"

zip="$out/MicChain-$ver-macOS-$arch.zip"
rm -f "$zip"
# --norsrc --noextattr: keep ._ AppleDouble junk out of the zip (v0.0.1 had it)
ditto -c -k --norsrc --noextattr --keepParent "$app" "$zip"
echo "$zip"
