#!/usr/bin/env bash
# Usage: scripts/package.sh <MicChain.app> <version|vX.Y.Z> <arm64|x86_64> [outdir]
# Ad-hoc signs the scanner and the bundle, checks version + arch, zips to <outdir>/MicChain-<version>-macOS-<arch>.zip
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

# Fixed identity, so macOS treats every release as the same app. Two calls: --deep with -r would break the scanner.
requirement='designated => identifier "com.lacedon.micchain.app"'
codesign --force -s - "$app/Contents/MacOS/micchain_scanner"
codesign --force -s - "-r=$requirement" "$app"
codesign --verify --deep --strict --verbose=2 "$app"
if ! codesign -d -r- "$app" 2>/dev/null | grep -qxF "$requirement"; then
    echo "error: designated requirement is not: $requirement" >&2; exit 1
fi

zip="$out/MicChain-$ver-macOS-$arch.zip"
rm -f "$zip"
# --norsrc --noextattr: keep ._ AppleDouble junk out of the zip (v0.0.1 had it)
ditto -c -k --norsrc --noextattr --keepParent "$app" "$zip"
echo "$zip"
