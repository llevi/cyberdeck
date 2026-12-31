#!/bin/bash
# Usage: ./build.sh uart-921600 | heltec-oled
set -e
cd "$(dirname "$0")"
NAME=$1
[ -f "patches/$NAME.patch" ] || { echo "Usage: $0 uart-921600 | heltec-oled"; exit 1; }
SDR=1e8715f04a7776cadf5767db8613c9cd23200b75
IDF=25fe69f946311abdaf9ad56591f25fedbc20ac98
PATCH="$PWD/patches/$NAME.patch"
mkdir -p work; cd work
export IDF_TOOLS_PATH="$PWD/tools"
if [ ! -d idf ]; then
  git init -q idf
  git -C idf remote add origin https://github.com/espressif/esp-idf   # the submodules have relative addresses
  git -C idf fetch --depth 1 https://github.com/espressif/esp-idf "$IDF"
  git -C idf checkout -q FETCH_HEAD
  git -C idf submodule update --init --recursive --depth 1
fi
if [ ! -d "sdr-$NAME" ]; then
  git clone https://github.com/ESPARGOS/esp-sdr "sdr-$NAME"
  git -C "sdr-$NAME" checkout -q "$SDR"
  git -C "sdr-$NAME" submodule update --init
  git -C "sdr-$NAME" apply "$PATCH"
fi
python3 idf/tools/idf_tools.py install --targets esp32s3 required cmake ninja
idf/install.sh esp32s3
source idf/export.sh
# cmake and ninja are needed on the PATH as well
PATH="$(dirname "$(find "$IDF_TOOLS_PATH" -name ninja -type f | head -1)"):$(dirname "$(find "$IDF_TOOLS_PATH" -path '*bin/cmake' -type f | head -1)"):$PATH"
export PATH
python "sdr-$NAME/tools/build_firmware.py" --profile esp32s3 --version "1e8715f-$NAME" \
  --output "$PWD/out-$NAME" --build-root "$PWD/build-$NAME" --jobs 2
echo "Done: work/out-$NAME"
