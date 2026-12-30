#!/bin/bash
# Makes the files for updates over Wi-Fi from the last build.
# Usage: ./make_ota.sh <build folder> <folder>     (../../ota = every deck sees the new version after the next push!)
set -e; cd "$(dirname "$0")"
OUT=${2:?folder is missing}; BOARD=heltec-v3
V=$(sed -n 's/^#define DECK_VERSION "\(.*\)"/\1/p' src/core/version.h); F=deck-menu-$V.bin
B=$1/out/deck_menu.bin
grep -aq "=== Deck $V ===" $B || { echo "The build is not version $V: run idf/build.sh first."; exit 1; }
mkdir -p "$OUT"; cp $B "$OUT/$F"
SIZE=$(stat -c %s "$OUT/$F"); SHA=$(sha256sum "$OUT/$F" | cut -d' ' -f1)
cat > "$OUT/version.json" <<J
{
  "board": "$BOARD",
  "version": "$V",
  "file": "$F",
  "size": $SIZE,
  "sha256": "$SHA"
}
J
cat "$OUT/version.json"
