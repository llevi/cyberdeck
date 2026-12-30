#!/bin/bash
# Decoder test + screen pictures on this computer. Needs one "pio run" first (it downloads U8g2).
set -e; cd "$(dirname "$0")"; B=${1:-${TMPDIR:-/tmp}/deck-test}; mkdir -p "$B/out"
U=../.pio/libdeps/heltec_v3/U8g2/src/clib
[ -f $B/u8g2.a ] || { for f in $U/*.c; do echo $f; done | xargs -P2 -I{} sh -c 'gcc -O1 -w -c {} -o '$B'/$(basename {} .c).o'; ar rcs $B/u8g2.a $B/*.o; }
g++ -std=c++17 -g -O1 -fsanitize=address,undefined -Wall -I$U host_test.cpp $B/u8g2.a -o $B/t
cd $B && ASAN_OPTIONS=detect_leaks=0 ./t
