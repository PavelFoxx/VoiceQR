#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
dest="$PWD/.work/win"
mkdir -p "$dest/native"
tools="$dest/llvm-mingw-20261215-ucrt-macos-universal"
if [ ! -x "$tools/bin/x86_64-w64-mingw32-clang" ]; then
  curl -fsSL --retry 3 'https://github.com/mstorsjo/llvm-mingw/releases/download/20261215/llvm-mingw-20261215-ucrt-macos-universal.tar.xz' -o "$dest/llvm.tar.xz"
  echo "b4351e7d29b9b0a706802a29e9006b0c617e06608d8d781d521d463c783bf46c  $dest/llvm.tar.xz" | shasum -c - -a 256
  tar xf "$dest/llvm.tar.xz" -C "$dest"
fi
scripts/prepare.sh
export PATH="$tools/bin:$PATH"
cmake -S . -B "$dest/build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_SYSTEM_NAME=Windows -DCMAKE_SYSTEM_PROCESSOR=x86_64 \
  -DCMAKE_C_COMPILER=x86_64-w64-mingw32-clang -DCMAKE_CXX_COMPILER=x86_64-w64-mingw32-clang++ -DCMAKE_RC_COMPILER=x86_64-w64-mingw32-windres
cmake --build "$dest/build" --parallel 6
cp "$dest/build/"{codec2,voiceqr}.dll "$dest/native/"
