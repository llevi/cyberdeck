#!/bin/bash
# The WebDAV client against a real rclone server, over HTTP and HTTPS.
# RCLONE=<rclone program> MBEDTLS=<mbedTLS 3.6 folder, ESP-IDF has one> test/dav_servers.sh <work folder>
# It leaves a small test folder (data.*) in the work folder.
set -e; cd "$(dirname "$0")"; B=$(realpath "${1:?work folder}"); R=${RCLONE:-rclone}; M=${MBEDTLS:-$IDF_PATH/components/mbedtls/mbedtls}
if [ ! -f "$B/mbedtls.a" ]; then
  mkdir -p "$B/mbed"
  for f in "$M"/library/*.c; do echo "$f"; done | xargs -P3 -I{} sh -c 'gcc -O1 -w -I"$1/include" -I"$1/library" -c "$3" -o "$2/mbed/$(basename "$3" .c).o"' sh "$M" "$B" {}
  ar rcs "$B/mbedtls.a" "$B"/mbed/*.o
fi
g++ -std=c++17 -g -O1 -fsanitize=address,undefined -Wall -pthread -I"$M/include" dav_test.cpp "$B/mbedtls.a" -o "$B/dav"
K="$B/keys"; mkdir -p "$K"
for n in ca other; do openssl req -x509 -newkey rsa:2048 -nodes -days 30 -subj "/CN=test $n" -keyout "$K/$n.key" -out "$K/$n.pem" 2>/dev/null; done
openssl req -newkey rsa:2048 -nodes -subj /CN=localhost -keyout "$K/server.key" -out "$K/server.csr" 2>/dev/null
echo subjectAltName=DNS:localhost > "$K/san"
openssl x509 -req -in "$K/server.csr" -CA "$K/ca.pem" -CAkey "$K/ca.key" -CAcreateserial -days 30 -extfile "$K/san" -out "$K/server.pem" 2>/dev/null
run() {                                                # run <port> [https]
  local D P=$1 S=() bad=0; D=$(mktemp -d -p "$B" data.XXXXXX); [ -z "$2" ] || S=(--cert "$K/server.pem" --key "$K/server.key")
  mkdir -p "$D/Árvíz & <tűrő>" "$D/empty" "$D/big"; printf 'hello deck!\n' > "$D/hello.txt"; printf 'yes' > "$D/100% \"true\" #1?.txt"; printf 1 > "$D/a+b;c=d.txt"; touch "$D/zero"; printf 41 > "$D/%41.txt"; printf x > "$D/Árvíz & <tűrő>/belső.txt"; head -c 300000 /dev/urandom > "$D/large.bin"; for i in $(seq 200); do touch "$D/big/f$i"; done
  "$R" serve webdav "$D" --config /dev/null --addr 127.0.0.1:$P --user deck --pass 'p:a ss' "${S[@]}" --dir-cache-time 0s --vfs-cache-mode ${CACHE:-off} --rc --rc-no-auth --rc-addr 127.0.0.1:$((P+1)) -q > "$B/rclone$2.log" 2>&1 &
  for i in $(seq 50); do (exec 3<>/dev/tcp/127.0.0.1/$P) 2>/dev/null && break; sleep .1; done
  if [ -z "$2" ]; then ASAN_OPTIONS=detect_leaks=0 "$B/dav" $P "$D" || bad=1; else ASAN_OPTIONS=detect_leaks=0 "$B/dav" $P "$D" "$K/ca.pem" "$K/other.pem" || bad=1; fi
  curl -s --max-time 5 -X POST http://127.0.0.1:$((P+1))/core/quit > /dev/null; return $bad      # no signals: some containers forbid them
}
Q=$((20000 + RANDOM % 20000)); run $Q & A=$!; run $((Q+2)) https & C=$!; wait $A && wait $C
