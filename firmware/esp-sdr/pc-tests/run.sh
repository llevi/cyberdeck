#!/bin/bash
# PC tests for the OLED spectrum. Usage: ./run.sh <esp-sdr folder with heltec-oled.patch applied>
set -e
M=$(cd "$1" && pwd)/main; cd "$(dirname "$0")"; O=$(mktemp -d); mkdir "$O/out"
C="gcc -O1 -Wall -Ifake -I$M/oled -I$M/common -I$M"; B="$M/oled/band_spectrum.c $M/oled/band_screen.c"
$C test.c $B "$M/oled/oled_ssd1306.c" -lm -o "$O/test"
$C -Wno-misleading-indentation -Wno-parentheses glue.c $B -lm -o "$O/glue"     # has its own fake display
cd "$O"; ./test; ./glue; echo "Files: $O"
