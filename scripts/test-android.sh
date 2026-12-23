#!/bin/bash
set -eu
source "$(dirname "$0")/env.sh"
serial="${1:-emulator-5554}"
adb -s "$serial" install -r artifacts/VoiceQR-Player-debug.apk
adb -s "$serial" install -r apps/android/app/build/outputs/apk/androidTest/debug/app-debug-androidTest.apk
adb -s "$serial" shell am instrument -w -e class dev.voiceqr.player.RoundTrip dev.voiceqr.player.test/androidx.test.runner.AndroidJUnitRunner | tee .work/instrument.log
grep -q 'OK (' .work/instrument.log
