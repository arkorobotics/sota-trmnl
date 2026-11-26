#!/usr/bin/env bash
# Builds both TRMNL models and writes one merged image per model to firmware/release/:
#   sota-trmnl-og-v<version>.bin     original OG (ESP32-C3)
#   sota-trmnl-gen2-v<version>.bin   OG gen 2 (ESP32-C5)
# plus an app-only *-update.bin for each, flashed at 0x10000, which keeps Wi-Fi and presets
# (the merged image overwrites the settings area with blank bytes).
# Each image holds bootloader + partition table + boot_app0 + app and is written at offset 0x0,
# so it can be flashed from a browser (https://espressif.github.io/esptool-js/) with no tools installed.
set -euo pipefail

cd "$(dirname "$0")/.."
PIO="${PIO:-$(command -v pio || echo ~/.platformio/penv/bin/pio)}"
PY="$(dirname "$PIO")/python"
[ -x "$PY" ] || PY=python3
ESPTOOL=~/.platformio/packages/tool-esptoolpy/esptool.py

VERSION=$(sed -n 's/.*FW_VERSION *"\(.*\)".*/\1/p' src/board.h)
mkdir -p release

build() {  # env  chip  name
  local env=$1 chip=$2 name=$3
  "$PIO" run -e "$env"
  # Flash offsets come from PlatformIO itself (the C5 bootloader sits at 0x2000, the C3's at 0x0).
  local args
  args=$("$PIO" project metadata -e "$env" --json-output | "$PY" -c '
import json, sys
env = sys.argv[1]
d = json.load(sys.stdin)[env]
parts = [(i["offset"], i["path"]) for i in d["extra"]["flash_images"]]
parts.append(("0x10000", ".pio/build/%s/firmware.bin" % env))
print(" ".join("%s %s" % p for p in parts))' "$env")
  local out="release/sota-trmnl-$name-v$VERSION.bin"
  # shellcheck disable=SC2086
  "$PY" "$ESPTOOL" --chip "$chip" merge-bin -o "$out" $args
  cp ".pio/build/$env/firmware.bin" "release/sota-trmnl-$name-v$VERSION-update.bin"
  echo "→ $out (fresh install, offset 0x0) and ${out%.bin}-update.bin (update, offset 0x10000)"
}

build trmnl_og   esp32c3 og
build trmnl_gen2 esp32c5 gen2
