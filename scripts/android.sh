#!/bin/bash
set -eu
source "$(dirname "$0")/env.sh"
scripts/prepare.sh
mkdir -p apps/android/app/src/main/assets artifacts
cp native/codec2/COPYING apps/android/app/src/main/assets/Codec2-LGPL.txt
cp native/jabcode/LICENSE apps/android/app/src/main/assets/JAB-MIT.txt
cp docs/licenses/*.txt apps/android/app/src/main/assets/
mkdir -p apps/android/app/src/androidTest/assets
cp tests/fixtures/*.png tests/fixtures/studio.vqr apps/android/app/src/androidTest/assets/
if [ "$#" = 0 ]; then set -- assembleDebug; fi
if [ -x "$root/.work/gradle-8.11.1/bin/gradle" ]; then
 "$root/.work/gradle-8.11.1/bin/gradle" -p apps/android --console=plain "$@"
else
 apps/android/gradlew -p apps/android --console=plain "$@"
fi
if [ -f apps/android/app/build/outputs/apk/debug/app-debug.apk ]; then
 cp apps/android/app/build/outputs/apk/debug/app-debug.apk artifacts/VoiceQR-Player-debug.apk
fi
