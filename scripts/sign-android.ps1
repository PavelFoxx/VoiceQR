param(
    [string]$BuildTools = "35.0.0",
    [string]$SigningDirectory = "$env:LOCALAPPDATA\VoiceQR\Signing"
)
$ErrorActionPreference = 'Stop'
Push-Location "$PSScriptRoot/.."
try {
    $apkDir = "apps/android/app/build/outputs/apk/release"
    $metadata = Get-Content "$apkDir/output-metadata.json" -Raw | ConvertFrom-Json
    $target = switch ($metadata.applicationId) {
        "dev.voiceqr.player" { "VoiceQR-Player.apk" }
        "dev.voiceqr.player.parallel" { "VoiceQR-Player-parallel.apk" }
        default { throw "Unknown Android application" }
    }
    $key = Join-Path $SigningDirectory 'player.p12'
    $pass = Join-Path $SigningDirectory 'store.pass'
    New-Item -ItemType Directory -Force $SigningDirectory,artifacts | Out-Null
    if (!(Test-Path -LiteralPath $key)) {
        if (!(Test-Path -LiteralPath $pass)) {
            $bytes = [System.Security.Cryptography.RandomNumberGenerator]::GetBytes(32)
            [System.IO.File]::WriteAllText($pass, [Convert]::ToHexString($bytes))
        }
        & "$env:JAVA_HOME\bin\keytool.exe" -genkeypair -storetype PKCS12 -keystore $key -storepass:file $pass -alias voiceqr -keyalg RSA -keysize 3072 -validity 10000 -dname "CN=VoiceQR Player"
        if ($LASTEXITCODE) { throw 'Signing key generation failed' }
    }
    & "$env:JAVA_HOME\bin\java.exe" -jar "$env:ANDROID_HOME\build-tools\$BuildTools\lib\apksigner.jar" sign --ks $key --ks-pass "file:$pass" --v4-signing-enabled false --out "artifacts/$target" "$apkDir/app-release-unsigned.apk"
    if ($LASTEXITCODE) { throw 'APK signing failed' }
    Get-Item "artifacts/$target" | Select-Object Name, Length
} finally {
    Pop-Location
}
