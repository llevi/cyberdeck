#!/bin/bash
# The Files session and the net task from src/net.cpp on a PC, with random start and stop.   test/session.sh <work folder> (after dav_servers.sh)
set -e; cd "$(dirname "$0")"; B=${1:?work folder}; mkdir -p $B
python3 - ../src/net.cpp > $B/session_part.h <<'P'
import sys
t=open(sys.argv[1]).read(); a=t.index('// ---------- Files: one job'); z=t.index('\n}\n',t.index('static void netTask(void*) {'))+3
n=next(l for l in t.split('\n') if l.startswith('void netStart(')); m=next(l for l in t.split('\n') if l.startswith('void netStop('))
print(t[a:z]+n+'\n'+m)
P
g++ -std=c++17 -g -O1 -fsanitize=address,undefined -I$B -I"${MBEDTLS:-$IDF_PATH/components/mbedtls/mbedtls}/include" session_test.cpp $B/mbedtls.a -o $B/session -lpthread
ASAN_OPTIONS=detect_leaks=0 $B/session
