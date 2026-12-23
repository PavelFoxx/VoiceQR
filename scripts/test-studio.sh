#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
for ext in m4a mp3; do ffmpeg -y -v error -i tests/fixtures/hello.wav -ar 44100 -ac 2 ".work/sample.$ext"; done
swiftc -O -swift-version 5 -import-objc-header native/voiceqr-core/voiceqr.h apps/desktop/{Codec,Media,Studio}.swift tests/integration/StudioTests.swift -L .work/mac -lvoiceqr -Xlinker -rpath -Xlinker "$PWD/.work/mac" -o .work/studio-test
.work/studio-test
