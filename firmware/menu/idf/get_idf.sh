#!/bin/bash
# Installs ESP-IDF 5.5.7 for the ESP32-S3.   ./get_idf.sh <folder>    then: export IDF_PATH=<folder>/idf55 IDF_TOOLS_PATH=<folder>/tools
set -e; T=${1:?folder}; mkdir -p "$T"; export IDF_TOOLS_PATH="$T/tools"
[ -f "$T/idf.ok" ] || { rm -rf "$T/idf55"; git clone -q --depth 1 --shallow-submodules --recursive -j 4 --branch v5.5.7 https://github.com/espressif/esp-idf "$T/idf55"; "$T/idf55/install.sh" esp32s3; python3 "$T/idf55/tools/idf_tools.py" install cmake ninja; touch "$T/idf.ok"; }
echo "ready: $T"
