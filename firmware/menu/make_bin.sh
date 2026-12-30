#!/bin/bash
# Joins bootloader, partition table and program into ONE file for address 0x0.
set -e; cd "$(dirname "$0")"
: "${PLATFORMIO_CORE_DIR:=$HOME/.platformio}"; B=.pio/build/heltec_v3; mkdir -p release
${ESPTOOL:-esptool} --chip esp32s3 merge-bin -o release/deck-menu-1.0.bin --flash-mode keep --flash-freq keep --flash-size keep \
  0x0 $B/bootloader.bin 0x8000 $B/partitions.bin \
  0xe000 $PLATFORMIO_CORE_DIR/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin 0x10000 $B/firmware.bin
cp $B/firmware.bin release/deck-menu-1.0-update-0x10000.bin
