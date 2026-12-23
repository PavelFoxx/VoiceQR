#!/bin/bash
set -eu
source "$(dirname "$0")/env.sh"
if adb devices | grep -q '^emulator-5554'; then echo 'Port 5554 already in use';exit 1;fi
.work/venv/bin/python tests/integration/camera_frame.py
CAMERA_SOURCE="imagefile:$PWD/.work/camera.png" scripts/emulator.sh >.work/camera-emu.log 2>&1 &
emu=$!
trap 'if kill -0 "$emu" 2>/dev/null; then adb -s emulator-5554 emu kill || true; fi' EXIT
for i in {1..100}; do
 sleep 3
 kill -0 "$emu"
 if [ "$(adb -s emulator-5554 shell getprop sys.boot_completed 2>/dev/null | tr -d '\r')" = "1" ]; then break; fi
done
scripts/test-android.sh
scripts/test-camera.sh
