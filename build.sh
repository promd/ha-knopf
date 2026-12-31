#!/bin/bash
# Baut die Firmware und ein einzelnes Image zum Flashen ab Adresse 0
set -e
cd "$(dirname "$0")"
export IDF_COMPONENT_MANAGER=0
command -v idf.py >/dev/null || . "$IDF_PATH/export.sh" >/dev/null
idf.py -B "${BUILD_DIR:-build}" build
cd "${BUILD_DIR:-build}" && python -m esptool --chip esp32s3 merge_bin -o knopf-komplett.bin @flash_args
