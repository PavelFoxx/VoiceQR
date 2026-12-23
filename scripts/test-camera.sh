#!/bin/bash
set -eu
source "$(dirname "$0")/env.sh"
serial="${1:-emulator-5554}"
case "$serial" in emulator-*) ;; *) exit 2 ;; esac
adb -s "$serial" install -r -g artifacts/VoiceQR-Player-debug.apk
adb -s "$serial" install -r apps/android/app/build/outputs/apk/androidTest/debug/app-debug-androidTest.apk
adb -s "$serial" shell am instrument -w -e class dev.voiceqr.player.CameraTest -e virtualcamera true dev.voiceqr.player.test/androidx.test.runner.AndroidJUnitRunner | tee .work/camera-instrument.log
grep -q 'OK (' .work/camera-instrument.log
