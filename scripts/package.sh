#!/usr/bin/env bash
# Usage: scripts/package.sh <MicChain.app> <version|vX.Y.Z> <arm64|x86_64> [outdir]
# The x86_64 download takes a universal app (arm64 + x86_64): build it with CMAKE_OSX_ARCHITECTURES="arm64;x86_64".
# Ad-hoc signs the scanner and the bundle, checks version + arch, zips to <outdir>/MicChain-<version>-macOS-<arch>.zip
set -euo pipefail
app="${1:?app path}"; ver="${2:?version}"; arch="${3:?arch}"; out="${4:-.}"
ver="${ver#v}"
mkdir -p "$out"

plist_ver=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$app/Contents/Info.plist")
if [[ "$plist_ver" != "$ver" ]]; then
    echo "error: Info.plist CFBundleShortVersionString=$plist_ver, expected $ver" >&2; exit 1
fi
# Installed Intel copies only ask for the x86_64 name: universal, they turn native on Apple silicon with that update.
case "$arch" in
    arm64) want="arm64" ;;
    x86_64) want="arm64 x86_64" ;;
    *) echo "error: unknown arch $arch" >&2; exit 1 ;;
esac
for bin in "$app/Contents/MacOS/MicChain" "$app/Contents/MacOS/micchain_scanner"; do
    [[ -f "$bin" ]] || { echo "error: missing $bin" >&2; exit 1; }
    lipo -archs "$bin" >/dev/null || { echo "error: $bin is not Mach-O" >&2; exit 1; }
done
files=$(find "$app/Contents" -type f)
# every Mach-O file in the bundle has exactly these architectures
while IFS= read -r bin; do
    have=$(lipo -archs "$bin" 2>/dev/null) || continue # not Mach-O
    have=$(tr ' ' '\n' <<<"$have" | grep . | sort | xargs)
    [[ "$have" == "$want" ]] || { echo "error: $bin is '$have', the $arch zip needs '$want'" >&2; exit 1; }
done <<<"$files"
# JUCE plugins with visible symbols bind to exported C++ symbols of the app, which can crash it (#74).
for bin in "$app/Contents/MacOS/MicChain" "$app/Contents/MacOS/micchain_scanner"; do
    for a in $want; do
        exported=$(nm -gU -arch "$a" "$bin")
        [[ -z "$exported" ]] || { echo "error: $bin ($a) exports symbols, link it with -no_exported_symbols" >&2; exit 1; }
    done
done

# Fixed identity, so macOS treats every release as the same app. Two calls: --deep with -r would break the scanner.
requirement='designated => identifier "com.lacedon.micchain.app"'
codesign --force -s - "$app/Contents/MacOS/micchain_scanner"
codesign --force -s - "-r=$requirement" "$app"
codesign --verify --deep --strict --all-architectures --verbose=2 "$app"
for a in $want; do
    if ! codesign -d --arch "$a" -r- "$app" 2>/dev/null | grep -qxF "$requirement"; then
        echo "error: $a designated requirement is not: $requirement" >&2; exit 1
    fi
done

zip="$out/MicChain-$ver-macOS-$arch.zip"
rm -f "$zip"
# --norsrc --noextattr: keep ._ AppleDouble junk out of the zip (v0.0.1 had it)
ditto -c -k --norsrc --noextattr --keepParent "$app" "$zip"
echo "$zip"
