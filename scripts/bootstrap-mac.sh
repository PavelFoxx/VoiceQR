#!/bin/bash
# Optional bootstrap for an Intel Mac with Xcode Command Line Tools.
set -eu
source "$(dirname "$0")/env.sh"
mkdir -p .work
fetch() {
  local url="$1" path="$2" checksum="$3"
  if [ ! -f "$path" ]; then curl --fail --location --retry 4 "$url" -o "$path"; fi
  printf '%s  %s\n' "$checksum" "$path" | shasum -a 256 -c -
}
if [ ! -x "$JAVA_HOME/bin/java" ]; then
  fetch 'https://corretto.aws/downloads/resources/17.0.21.1.2/amazon-corretto-17.0.21.1.2-macosx-x64.tar.gz' .work/jdk.tar.gz 015521f588ea39cb595a05b8b40ae7151ee6b68ea56813f3011924e2e21cfcb0
  mkdir -p .work/jdk
  tar xf .work/jdk.tar.gz --strip-components=1 -C .work/jdk
  export JAVA_HOME="$PWD/.work/jdk/Contents/Home"
fi
if [ ! -x "$ANDROID_HOME/cmdline-tools/latest/bin/sdkmanager" ]; then
  fetch 'https://dl.google.com/android/repository/commandlinetools-mac-11076708_latest.zip' .work/sdk.zip 7bc5c72ba0275c80a8f19684fb92793b83a6b5c94d4d179fc5988930282d7e64
  mkdir -p "$ANDROID_HOME/cmdline-tools"
  unzip -qo .work/sdk.zip -d .work
  mv .work/cmdline-tools "$ANDROID_HOME/cmdline-tools/latest"
fi
if [ ! -x .work/gradle-8.11.1/bin/gradle ]; then
  fetch 'https://downloads.gradle.org/distributions/gradle-8.11.1-bin.zip' .work/gradle.zip f397b287023acdba1e9f6fc5ea72d22dd63669d59ed4a289a29b1a76eee151c6
  unzip -qo .work/gradle.zip -d .work
fi
sdkmanager 'platform-tools' 'platforms;android-35' 'build-tools;35.0.0' 'ndk;28.2.13676358' 'cmake;3.22.1'
if [ "${1:-}" = --emulator ]; then sdkmanager 'emulator' 'system-images;android-30;default;x86_64'; fi
python3 -m venv .work/venv
.work/venv/bin/python -m pip install -r tests/requirements.txt
