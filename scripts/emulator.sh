#!/bin/bash
set -eu
source "$(dirname "$0")/env.sh"
export ANDROID_AVD_HOME="$root/.work/avd"
mkdir -p "$ANDROID_AVD_HOME"
if [ ! -f "$ANDROID_AVD_HOME/VoiceQR.ini" ]; then
 echo no | avdmanager create avd --name VoiceQR --package 'system-images;android-30;default;x86_64' --device pixel_4
fi
exec "$ANDROID_HOME/emulator/emulator" -avd VoiceQR -no-window -no-snapshot -no-boot-anim -no-audio -gpu swiftshader_indirect -memory 2048 -cores 2 -camera-back "${CAMERA_SOURCE:-virtualscene}" -no-metrics
