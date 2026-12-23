#!/bin/bash
set -eu
source "$(dirname "$0")/env.sh"
scripts/android.sh assembleRelease
# Keep the local update key out of the repo and the downloadable build.
umask 077
dir="$HOME/Library/Application Support/VoiceQR/Signing"
mkdir -p "$dir"
key="$dir/player.p12"
pass="$dir/store.pass"
if [ ! -e "$key" ]; then
 if [ ! -e "$pass" ]; then openssl rand -hex 32 > "$pass"; fi
 keytool -genkeypair -storetype PKCS12 -keystore "$key" -storepass:file "$pass" -alias voiceqr -keyalg RSA -keysize 3072 -validity 10000 -dname "CN=VoiceQR Player"
fi
tools="$ANDROID_HOME/build-tools/35.0.0"
out=artifacts/VoiceQR-Player.apk
"$tools/apksigner" sign --ks "$key" --ks-pass "file:$pass" --v4-signing-enabled false --out "$out" apps/android/app/build/outputs/apk/release/app-release-unsigned.apk
"$tools/apksigner" verify --verbose "$out"
"$tools/zipalign" -P 16 -c 4 "$out"
"$tools/aapt" dump badging "$out" | grep -E "sdkVersion|targetSdkVersion|native-code|uses-permission"
chmod 644 "$out"
