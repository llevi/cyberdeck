#!/bin/bash
# Test + screen pictures on a PC.   test/run.sh <work folder>
set -e; cd "$(dirname "$0")"; B=${1:-${TMPDIR:-/tmp}/deck-test}; mkdir -p "$B/out"
U=${U8G2:-$B/u8g2/csrc}; [ -d "$U" ] || git clone -q --depth 1 https://github.com/olikraus/u8g2 "$B/u8g2"
[ -f $B/u8g2.a ] || { for f in $U/*.c; do echo $f; done | xargs -P3 -I{} sh -c 'gcc -O1 -w -c {} -o '$B'/$(basename {} .c).o'; ar rcs $B/u8g2.a $B/*.o; }
gcc -g -fsanitize=address,undefined -Wall accept_test.c -o $B/a && ASAN_OPTIONS=detect_leaks=0 $B/a
g++ -std=c++17 -g -O1 -fsanitize=address,undefined -Wall -Ifake -I$U host_test.cpp ../src/storage.cpp $B/u8g2.a -o $B/t
cd $B && ASAN_OPTIONS=detect_leaks=0 timeout 100 ./t
