#!/usr/bin/env bash
# DonniesTab5 — Safe M5Stack Tab5 (ESP32-P4 USB-Serial/JTAG 303a:1001) Flash Helper
# Usage:
#   ./firmware/flash.sh            # auto-detect Tab5 port & prompt for confirmation
#   ./firmware/flash.sh --yes      # flash non-interactively
#   ./firmware/flash.sh --port /dev/ttyACM1

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
AUTO_YES=0
CUSTOM_PORT=""

while [[ $# -gt 0 ]]; do
    case "$1" in
        --yes|-y)
            AUTO_YES=1
            shift
            ;;
        --port|-p)
            CUSTOM_PORT="${2:-}"
            if [[ -z "$CUSTOM_PORT" ]]; then
                echo "Error: --port requires a device path." >&2
                exit 1
            fi
            shift 2
            ;;
        --help|-h)
            echo "Usage: $0 [--yes] [--port /dev/ttyACM*]"
            exit 0
            ;;
        *)
            echo "Unknown argument: $1" >&2
            exit 1
            ;;
    esac
done

PIO_BIN="${PIO_BIN:-}"
if [[ -z "$PIO_BIN" ]]; then
    if [[ -x "$HOME/.local/bin/pio" ]]; then
        PIO_BIN="$HOME/.local/bin/pio"
    elif command -v pio >/dev/null 2>&1; then
        PIO_BIN="$(command -v pio)"
    else
        echo "Error: PlatformIO ('pio') not found in ~/.local/bin/pio or PATH." >&2
        exit 1
    fi
fi

detect_tab5_port() {
    # 1. Prefer stable by-id symlink matching Espressif USB JTAG/serial debug unit (303a:1001)
    shopt -s nullglob
    local by_id_matches=(/dev/serial/by-id/*Espressif_USB_JTAG*)
    shopt -u nullglob
    if [[ ${#by_id_matches[@]} -gt 0 ]]; then
        echo "${by_id_matches[0]}"
        return 0
    fi

    # 2. Fallback: inspect /dev/ttyACM* via udevadm for VID:PID 303a:1001 (skips headsets/dongles!)
    shopt -s nullglob
    local acm_devs=(/dev/ttyACM*)
    shopt -u nullglob
    for dev in "${acm_devs[@]}"; do
        if command -v udevadm >/dev/null 2>&1; then
            local props
            props="$(udevadm info -q property -n "$dev" 2>/dev/null || true)"
            if grep -q '^ID_VENDOR_ID=303a$' <<<"$props" && grep -q '^ID_MODEL_ID=1001$' <<<"$props"; then
                echo "$dev"
                return 0
            fi
        fi
    done
    return 1
}

TARGET_PORT="$CUSTOM_PORT"
if [[ -z "$TARGET_PORT" ]]; then
    if ! TARGET_PORT="$(detect_tab5_port)"; then
        echo "Error: Could not find attached M5Stack Tab5 (Espressif USB JTAG 303a:1001)." >&2
        echo "Check USB-C cable connection or pass --port /dev/ttyACM* explicitly." >&2
        exit 1
    fi
fi

RESOLVED_TTY="$(readlink -f "$TARGET_PORT" 2>/dev/null || echo "$TARGET_PORT")"

echo "============================================================"
echo "  DonniesTab5 — M5Stack Tab5 Firmware Flasher (ESP32-P4)    "
echo "============================================================"
echo "  Firmware Project : $SCRIPT_DIR"
echo "  Target Port      : $TARGET_PORT"
echo "  Resolved Device  : $RESOLVED_TTY"
if [[ -f "$SCRIPT_DIR/.pio/build/m5stack-tab5/firmware.bin" ]]; then
    BIN_SIZE="$(stat -c '%s' "$SCRIPT_DIR/.pio/build/m5stack-tab5/firmware.bin")"
    echo "  Compiled Binary  : firmware.bin (${BIN_SIZE} bytes)"
fi
echo "============================================================"

if [[ "$AUTO_YES" -ne 1 ]]; then
    read -r -p "Flash DonniesTab5 Explorer firmware to $RESOLVED_TTY now? [y/N] " REPLY
    if [[ ! "$REPLY" =~ ^[Yy]$ ]]; then
        echo "Aborted by user."
        exit 0
    fi
fi

cd "$SCRIPT_DIR"
exec "$PIO_BIN" run -t upload --upload-port "$TARGET_PORT"
