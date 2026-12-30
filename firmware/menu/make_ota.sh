#!/bin/bash
# Makes the signed files for updates over Wi-Fi from the last build.
# Usage: ./make_ota.sh <folder>     (../../ota = every deck sees the new version after the next push!)
# The private key stays outside the repo: UPDATE_SIGNING_KEY, or ~/.config/cyberdeck/ota-signing.pem
set -e; cd "$(dirname "$0")"
OUT=${1:?folder is missing}; KEY=${UPDATE_SIGNING_KEY:-$HOME/.config/cyberdeck/ota-signing.pem}; BOARD=heltec-v3
V=$(sed -n 's/^#define DECK_VERSION "\(.*\)"/\1/p' src/core/version.h); F=deck-menu-$V.bin
B=.pio/build/heltec_v3/firmware.bin
grep -aq "=== Deck $V ===" $B || { echo "The build is not version $V: run pio run first."; exit 1; }
mkdir -p "$OUT"; cp $B "$OUT/$F"
SIZE=$(stat -c %s "$OUT/$F"); SHA=$(sha256sum "$OUT/$F" | cut -d' ' -f1)
SIG=$(printf 'cyberdeck-update-1\n%s\n%s\n%s\n%s\n%s\n' $BOARD "$V" "$F" "$SIZE" "$SHA" | openssl dgst -sha256 -sign "$KEY" | od -An -v -tx1 | tr -d ' \n')
cat > "$OUT/version.json" <<J
{
  "board": "$BOARD",
  "version": "$V",
  "file": "$F",
  "size": $SIZE,
  "sha256": "$SHA",
  "sig": "$SIG"
}
J
cat "$OUT/version.json"
