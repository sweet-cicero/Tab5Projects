#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
cd "$REPO_ROOT"

mkdir -p "$REPO_ROOT/docs/manual/screens"

g++ -std=c++17 -O2 \
  -I docs/manual/capture/shims \
  -I firmware/include \
  -I firmware/src/ui \
  -I firmware/.pio/libdeps/m5stack-tab5/M5GFX/src \
  docs/manual/capture/render_firmware_screens.cpp \
  firmware/src/ui/ui_gfx.cpp \
  firmware/src/ui/ui_manager.cpp \
  firmware/src/ui/ui_trace.cpp \
  firmware/src/ui/ui_plots.cpp \
  firmware/src/ui/ui_home.cpp \
  firmware/src/ui/ui_audio.cpp \
  firmware/src/ui/ui_imu.cpp \
  firmware/src/ui/ui_camera.cpp \
  firmware/src/ui/ui_wireless.cpp \
  firmware/src/ui/ui_hardware.cpp \
  firmware/src/ui/ui_review.cpp \
  firmware/src/ui/ui_help.cpp \
  firmware/src/ui/ui_guide.cpp \
  firmware/src/ui/ui_symbols.cpp \
  -o /tmp/render_fw_screens -lz -lm

/tmp/render_fw_screens "$REPO_ROOT/docs/manual/screens"
rm -f /tmp/render_fw_screens

node "$REPO_ROOT/docs/manual/capture/capture_browser_screens.mjs"
