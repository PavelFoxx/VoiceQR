#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
scripts/prepare.sh
cmake -S . -B .work/mac -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_DEPLOYMENT_TARGET=14.0
cmake --build .work/mac -j 6
app="${VOICEQR_APP:-$PWD/artifacts/VoiceQR Studio.app}"
dir="$app/Contents"
mkdir -p "$dir"/{Frameworks,MacOS,Resources} .work/VoiceQR.iconset
cp native/codec2/COPYING "$dir/Resources/Codec2-LGPL.txt"
cp native/jabcode/LICENSE "$dir/Resources/JAB-MIT.txt"
cp docs/licenses/Codec2-ThirdParty.txt "$dir/Resources/"
cp docs/licenses/OpenCORE-AMR.txt "$dir/Resources/"
cp tests/fixtures/hello.wav "$dir/Resources/"
cp apps/desktop/Info.plist "$dir/"
cp .work/mac/lib{codec2,voiceqr}.dylib "$dir/Frameworks/"
if [ ! -f "$dir/Resources/VoiceQR.icns" ] || [ scripts/icon.swift -nt "$dir/Resources/VoiceQR.icns" ]; then
 swift scripts/icon.swift .work/VoiceQR.iconset
 iconutil -c icns .work/VoiceQR.iconset -o "$dir/Resources/VoiceQR.icns"
fi
swiftc -swift-version 5 -target x86_64-apple-macos14.0 -O -import-objc-header native/voiceqr-core/voiceqr.h apps/desktop/*.swift -L .work/mac -lvoiceqr -Xlinker -rpath -Xlinker @executable_path/../Frameworks -o "$dir/MacOS/VoiceQRStudio"
codesign --force --deep --sign - "$app"
codesign --verify --deep --strict "$app"
