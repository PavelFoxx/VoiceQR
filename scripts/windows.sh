#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
scripts/windows-native.sh
export NUGET_PACKAGES="$PWD/.work/win/nuget"
export DOTNET_CLI_TELEMETRY_OPTOUT=1
project=apps/windows/VoiceQRStudio.csproj
dotnet restore "$project" --locked-mode -r win-x64
dotnet publish "$project" -c Release -r win-x64 --no-restore -o .work/win/publish
python3 scripts/pack-windows.py
