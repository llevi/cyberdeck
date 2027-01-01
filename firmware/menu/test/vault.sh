#!/bin/bash
# The passphrase lock on a PC; compares the key calculation with Python's.   MBEDTLS=<folder> test/vault.sh <work folder>   (after dav_servers.sh)
set -e; cd "$(dirname "$0")"; B=${1:?work folder}; export ASAN_OPTIONS=detect_leaks=0
g++ -std=c++17 -g -O2 -DVAULT_MS=20 -fsanitize=address,undefined -Wall -Wno-misleading-indentation -I"${MBEDTLS:-$IDF_PATH/components/mbedtls/mbedtls}/include" vault_test.cpp "$B/mbedtls.a" -o "$B/vault" &
g++ -std=c++17 -g -O2 -DVAULT_MS=20 -fsanitize=address,undefined -Wall -Wno-misleading-indentation -Ifake_nvs -I"${MBEDTLS:-$IDF_PATH/components/mbedtls/mbedtls}/include" lock_test.cpp "$B/mbedtls.a" -o "$B/locktest"
wait
python3 - "$B/vault" <<'P'
import sys,subprocess,hashlib,random
for i in range(60):
    p=''.join(chr(random.randint(32,126)) for _ in range(random.choice([1,4,20,63,64]))); r=random.choice([1,2,3,1000,4097]); k=random.choice([1,7,200])
    p='x'+p[1:]; a=subprocess.run([sys.argv[1],p,str(r),str(k)],capture_output=True,text=True).stdout.strip()
    assert a==hashlib.pbkdf2_hmac('sha256',p.encode(),b'0123456789abcdef',r).hex(),(p,r)
print('OK: same keys as Python')
P
"$B/vault"
"$B/locktest" > "$B/lock.log" || { tail -3 "$B/lock.log"; exit 1; }; tail -1 "$B/lock.log"
