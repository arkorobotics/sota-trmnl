#!/usr/bin/env bash
# Flash sota-trmnl onto a TRMNL over USB (macOS / Linux).
#
#   tools/flash.sh                      build from source and do a clean install on an OG (ESP32-C3)
#   tools/flash.sh --gen2               the same for an OG gen 2 (ESP32-C5)
#   tools/flash.sh path/to/image.bin    clean install from a release image (no build, no PlatformIO needed)
#   tools/flash.sh --update [file]      update an existing sota-trmnl install, keeping Wi-Fi and presets
#
# Options:  --port <dev>   serial port (default: wait for one to appear)
#           --backup / --no-backup   save the current flash to backup/ first (default: ask)
#           --yes          don't ask before erasing
#
# A clean install ERASES the whole chip (stock firmware, its Wi-Fi and settings) before writing.
# Don't use --update on a TRMNL that still runs stock firmware: it keeps booting the stock app,
# and its full settings area stops sota-trmnl from saving Wi-Fi. This script checks for that.
set -euo pipefail

FW="$(cd "$(dirname "$0")/.." && pwd)"
ROOT="$(dirname "$FW")"

ENV=trmnl_og CHIP=esp32c3 FILE="" UPDATE=0 PORT="" BACKUP=ask YES=0
while [ $# -gt 0 ]; do
  case "$1" in
    --gen2) ENV=trmnl_gen2 CHIP=esp32c5 ;;
    --og) ENV=trmnl_og CHIP=esp32c3 ;;
    --update) UPDATE=1 ;;
    --port) PORT="$2"; shift ;;
    --backup) BACKUP=yes ;;
    --no-backup) BACKUP=no ;;
    --yes|-y) YES=1 ;;
    -h|--help) sed -n '2,17p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    -*) echo "Unknown option: $1 (see --help)" >&2; exit 2 ;;
    *) FILE="$1" ;;
  esac
  shift
done

say()  { printf '\n\033[1m%s\033[0m\n' "$*"; }
die()  { printf '\n\033[31mError:\033[0m %s\n' "$*" >&2; exit 1; }
ask()  {  # ask "question" default(y|n)
  local a hint="[y/N]"; [ "$2" = y ] && hint="[Y/n]"
  read -r -p "$1 $hint " a </dev/tty || a=""
  a=${a:-$2}; case "$a" in [Yy]*) return 0 ;; *) return 1 ;; esac
}

# ---- tools: PlatformIO's copies if present (the VS Code extension doesn't put them on PATH)
PIO="$(command -v pio || true)"
[ -z "$PIO" ] && [ -x "$HOME/.platformio/penv/bin/pio" ] && PIO="$HOME/.platformio/penv/bin/pio"
PY=python3
[ -n "$PIO" ] && [ -x "$(dirname "$PIO")/python" ] && PY="$(dirname "$PIO")/python"
if [ -f "$HOME/.platformio/packages/tool-esptoolpy/esptool.py" ]; then
  ESPTOOL=("$PY" "$HOME/.platformio/packages/tool-esptoolpy/esptool.py")
elif command -v esptool >/dev/null; then ESPTOOL=(esptool)
elif command -v esptool.py >/dev/null; then ESPTOOL=(esptool.py)
else die "esptool not found. Install PlatformIO, or run: pip install esptool"; fi

# ---- what to write
IMAGES=()
if [ -n "$FILE" ]; then
  [ -f "$FILE" ] || die "No such file: $FILE"
  case "$(basename "$FILE")" in
    *-og-*) CHIP=esp32c3 ;; *-gen2-*) CHIP=esp32c5 ;; *) CHIP=auto ;;
  esac
  case "$FILE" in *-update.bin) UPDATE=1 ;; esac
  if [ $UPDATE = 1 ]; then
    case "$FILE" in *-update.bin) ;; *) die "--update needs the …-update.bin file, not the full image." ;; esac
    IMAGES=(0x10000 "$FILE")
  else
    IMAGES=(0x0 "$FILE")
  fi
else
  [ -n "$PIO" ] || die "PlatformIO not found. Install it, or pass a release .bin from the GitHub Releases page."
  say "Building ${ENV}…"
  (cd "$FW" && "$PIO" run -e "$ENV")
  if [ $UPDATE = 1 ]; then
    IMAGES=(0x10000 "$FW/.pio/build/$ENV/firmware.bin")
  else
    # Bootloader, partition table, boot_app0 and app, at the offsets PlatformIO uses for this chip.
    LIST=$(cd "$FW" && "$PIO" project metadata -e "$ENV" --json-output | "$PY" -c '
import json, sys
env = sys.argv[1]
d = json.load(sys.stdin)[env]
for i in d["extra"]["flash_images"]:
    print(i["offset"]); print(i["path"])
print("0x10000"); print(".pio/build/%s/firmware.bin" % env)' "$ENV")
    while IFS= read -r off && IFS= read -r path; do
      case "$path" in /*) ;; *) path="$FW/$path" ;; esac
      IMAGES+=("$off" "$path")
    done <<< "$LIST"
  fi
fi

# ---- find the device in flashing (download) mode
find_port() { ls /dev/cu.usbmodem* /dev/ttyACM* 2>/dev/null | head -1 || true; }
if [ -z "$PORT" ]; then
  say "Put the TRMNL into flashing mode:"
  echo "  1. Switch it off and connect it to this computer with a USB-C data cable."
  echo "  2. Hold the BOOT button, switch it on, then release BOOT."
  if [ -n "$(find_port)" ]; then
    read -r -p "Press Enter once it's in flashing mode… " _ </dev/tty
  else
    echo "Waiting for it to appear (up to 3 minutes)…"
  fi
  for _ in $(seq 1 1800); do PORT=$(find_port); [ -n "$PORT" ] && break; sleep 0.1; done
  [ -n "$PORT" ] || die "No TRMNL found. Check the cable (some are charge-only) and try again."
fi
echo "Using $PORT"
sleep 1

ET=("${ESPTOOL[@]}" --chip "$CHIP" --port "$PORT" --before no_reset --after no_reset)
"${ET[@]}" read_mac >/dev/null 2>&1 || die "The TRMNL isn't answering on $PORT. It's probably not in flashing mode:
switch it off, hold BOOT, switch it on, release BOOT, and run this again."

# ---- update: refuse if it still runs (or holds data from) the stock firmware
if [ $UPDATE = 1 ]; then
  TMP=$(mktemp -d); trap 'rm -rf "$TMP"' EXIT
  "${ET[@]}" read_flash 0x9000 0x7000 "$TMP/head.bin" >/dev/null 2>&1 || die "Couldn't read the device."
  if ! "$PY" - "$TMP/head.bin" <<'EOF'
import struct, sys
d = open(sys.argv[1], "rb").read()
nvs, ota = d[:0x5000], d[0x5000:0x7000]
seqs = [struct.unpack_from("<I", ota, o)[0] for o in (0, 0x1000)]
seqs = [s for s in seqs if s not in (0, 0xFFFFFFFF)]
second_slot = bool(seqs) and (max(seqs) - 1) % 2 == 1
stock_nvs = b"wifi_last_index" in nvs or b"wifi_0_ssid" in nvs
sys.exit(1 if second_slot or stock_nvs else 0)
EOF
  then
    die "This TRMNL still has the stock firmware (or its data) on it, so an update won't work.
Run a clean install instead (this script without --update, or with the full image)."
  fi
fi

# ---- clean install: confirm, back up, erase
if [ $UPDATE = 0 ]; then
  if [ $YES = 0 ]; then
    echo
    echo "This ERASES everything on the TRMNL (including stock firmware, Wi-Fi and settings) and installs sota-trmnl."
    ask "Continue?" n || { echo "Nothing changed."; exit 0; }
  fi
  if [ $BACKUP = ask ]; then ask "Save a backup of the current flash first (about a minute)?" y && BACKUP=yes || BACKUP=no; fi
  if [ $BACKUP = yes ]; then
    MAC=$("${ET[@]}" read_mac 2>/dev/null | sed -n 's/^MAC: *//p' | head -1 | tr -d ':' | cut -c7-12)
    mkdir -p "$ROOT/backup"
    OUT="$ROOT/backup/trmnl-backup-${MAC:-unknown}-$(date +%Y%m%d-%H%M%S).bin"
    say "Backing up to ${OUT}…"
    "${ET[@]}" --baud 921600 read_flash 0 ALL "$OUT"
    echo "Saved. It contains your Wi-Fi password, so keep it private. To restore it:"
    echo "  esptool.py write_flash 0 $OUT"
  fi
  say "Erasing…"
  "${ET[@]}" erase_flash
fi

say "Writing sota-trmnl…"
"${ET[@]}" --baud 460800 write_flash "${IMAGES[@]}"

say "Done. Now switch the TRMNL off and on again WITHOUT holding BOOT."
if [ $UPDATE = 0 ]; then
  echo "It will show the Wi-Fi setup screen: join the SOTA-TRMNL network from your phone and pick your Wi-Fi."
else
  echo "It keeps your Wi-Fi and presets."
fi
