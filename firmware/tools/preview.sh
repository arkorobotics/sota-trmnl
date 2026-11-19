#!/bin/sh
# Build and run the desktop preview. Usage: tools/preview.sh [spots.json] [out.png]
# Without a JSON file it downloads the last 12 hours of spots.
set -e
cd "$(dirname "$0")/.."
OUT_DIR=.pio/preview
mkdir -p "$OUT_DIR"
JSON="${1:-$OUT_DIR/spots.json}"
PNG="${2:-preview.png}"
[ -n "$1" ] || curl -sf -o "$JSON" "https://api-db2.sota.org.uk/api/spots/-12/all/all"
AJ=$(ls -d .pio/libdeps/*/ArduinoJson/src 2>/dev/null | head -1)
[ -n "$AJ" ] || { echo "Run 'pio pkg install' first (needs ArduinoJson)"; exit 1; }
c++ -std=c++17 -O2 -Wall -I src -I "$AJ" -o "$OUT_DIR/preview" \
  tools/preview.cpp src/canvas.cpp src/spots.cpp src/spots_json.cpp src/layout.cpp src/fonts.cpp
"$OUT_DIR/preview" "$JSON" "$OUT_DIR/preview.pbm"
python3 -I -c "import sys; from PIL import Image; Image.open(sys.argv[1]).save(sys.argv[2])" "$OUT_DIR/preview.pbm" "$PNG"
echo "wrote $PNG"
