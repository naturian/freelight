#!/bin/bash
# Makes the app icon with the tools of macOS:  symbol.sh res/freelight-512.png Freelight.icns
set -euo pipefail
set=$(mktemp -d)/Freelight.iconset
mkdir "$set"
trap 'rm -rf "$(dirname "$set")"' EXIT
for s in 16 32 128 256; do
  sips -z $s $s "$1" --out "$set/icon_${s}x$s.png" >/dev/null
  sips -z $((2 * s)) $((2 * s)) "$1" --out "$set/icon_${s}x$s@2x.png" >/dev/null
done
cp "$1" "$set/icon_512x512.png"
iconutil -c icns "$set" -o "$2"
