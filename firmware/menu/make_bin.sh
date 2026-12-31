#!/bin/bash
# Makes the files for USB from the last build.   ./make_bin.sh <build folder>    -> release/
#   ...-usb-0x0.bin    for a new board (address 0x0): erases pairing and Wi-Fi, keeps the notes
#   ...-usb-0xe000.bin for a deck that already has the menu (address 0xe000): keeps everything
set -e; cd "$(dirname "$0")"; O=${1:?build folder}/out; mkdir -p release
V=$(sed -n 's/^#define DECK_VERSION "\(.*\)"/\1/p' src/core/version.h); T=${ESPTOOL:-esptool}
grep -aq "=== Deck $V ===" $O/deck_menu.bin || { echo "The build is not version $V: run idf/build.sh first."; exit 1; }
A="0xe000 $O/ota_data_initial.bin 0x10000 $O/deck_menu.bin"; K="--flash-mode keep --flash-freq keep --flash-size keep"
$T --chip esp32s3 merge-bin -o release/deck-menu-$V-usb-0x0.bin $K 0x0 $O/bootloader/bootloader.bin 0x8000 $O/partition_table/partition-table.bin $A
$T --chip esp32s3 merge-bin --target-offset 0xe000 -o release/deck-menu-$V-usb-0xe000.bin $K $A
cp $O/bootloader/bootloader.bin release/deck-$V-bootloader.bin; cp $O/partition_table/partition-table.bin release/deck-$V-partitions.bin   # for the step to the layout of 1.8
