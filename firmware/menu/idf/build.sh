#!/bin/bash
# ./build.sh <build folder>    needs ESP-IDF 5.5.7 (IDF_PATH and IDF_TOOLS_PATH, see get_idf.sh). The program is <build folder>/out/deck_menu.bin
set -e; HERE=$(cd "$(dirname "$0")"; pwd); B=${1:?build folder}
"$HERE/setup.sh" "$B"; for n in ninja cmake; do PATH="$(dirname "$(find "$IDF_TOOLS_PATH/tools" -path "*$n*" -name $n -type f | head -1)"):$PATH"; done; . "$IDF_PATH/export.sh" >/dev/null 2>&1; cd "$B/app"
idf.py -B "$B/out" -D SDKCONFIG="$B/sdkconfig" build
python "$HERE/check_structs.py" "$B/out/deck_menu.elf"      # all parts must agree about the memory layout
