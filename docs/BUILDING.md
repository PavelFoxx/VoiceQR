# Сборка VoiceQR

## Windows x64, PowerShell 7

Для сборки 1.7 под Windows использовались .NET SDK 10.0.400, Python 3.12, CMake 3.22.1, Ninja и LLVM-MinGW 20261215 UCRT x86_64. Распакуйте LLVM-MinGW в `.work/llvm`, добавьте его каталог bin, CMake и Ninja в PATH. CMake загрузит libogg, opus, opusfile и OpenCORE AMR с проверкой SHA-256. Для локальной сборки можно положить исходные архивы `libogg-1.3.6.tar.gz`, `opus-1.6.1.tar.gz`, `opencore-amr-0.1.6.tar.gz` и `opusfile-0.12.tar.gz` в `.work`.

```powershell
./scripts/prepare.ps1
cmake -G Ninja -S . -B .work/win/build -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=x86_64-w64-mingw32-clang -DCMAKE_CXX_COMPILER=x86_64-w64-mingw32-clang++ -DCMAKE_RC_COMPILER=x86_64-w64-mingw32-windres
cmake --build .work/win/build --target voiceqr --parallel 8
New-Item -ItemType Directory -Force .work/win/native
Copy-Item .work/win/build/*.dll .work/win/native/
$env:NUGET_PACKAGES = "$PWD/.work/win/nuget"
dotnet restore apps/windows -r win-x64 --locked-mode
dotnet publish apps/windows/VoiceQRStudio.csproj -c Release -r win-x64 --no-restore -o .work/win/publish
python scripts/pack-windows.py
```

Для Android нужны JAVA_HOME (JDK 17) и ANDROID_HOME с платформой 35, CMake 3.22.1, NDK и Build Tools. Сначала выполните `./scripts/prepare.ps1`. По умолчанию проект использует NDK 28.2.13676358. Для локальных сборок с NDK 27.2.12479018 и Build Tools 36.0.0 добавьте к Gradle параметры `"-Pvoiceqr.ndk=27.2.12479018" "-Pvoiceqr.buildTools=36.0.0"` и укажите `-BuildTools 36.0.0` при подписи. Для отдельной установки рядом с Player 1.0 добавьте `"-Pvoiceqr.parallelInstall=true"`.

```powershell
$assets = "apps/android/app/src/main/assets"
New-Item -ItemType Directory -Force $assets
Copy-Item native/codec2/COPYING "$assets/Codec2-LGPL.txt"
Copy-Item native/jabcode/LICENSE "$assets/JAB-MIT.txt"
Copy-Item docs/licenses/*.txt $assets
./apps/android/gradlew.bat -p apps/android :app:assembleRelease
./scripts/sign-android.ps1
```

Скрипт подписи использует `%LOCALAPPDATA%\VoiceQR\Signing` или каталог `-SigningDirectory`. При отсутствии player.p12 создаётся новый ключ. Для последующих обновлений сохраните player.p12 и store.pass приватно. У параллельной установки отдельная история.

## Сборка из корня проекта на Intel Mac

Нужны Xcode Command Line Tools, CMake и для сборки Windows .NET SDK 10.0.400. Первая загрузка инструментов и пакетов требует сети. Сборка Windows на Mac использует LLVM-MinGW и зафиксированные NuGet-пакеты. Публикация создаёт ZIP с двумя DLL и автономным WPF-приложением.

```bash
scripts/windows.sh
scripts/mac.sh
ditto -c -k --keepParent "artifacts/VoiceQR Studio.app" artifacts/VoiceQR-Studio-macOS-Intel.zip
# На новой машине для сборки Android и проверок
scripts/bootstrap-mac.sh --emulator
scripts/release.sh
# Перепаковать исходники и обновить контрольные суммы после сборки
python3 scripts/pack-windows.py
```

Android-скрипт создаёт при необходимости локальный ключ подписи в `~/Library/Application Support/VoiceQR/Signing`. Для следующих обновлений сохраните каталог приватно. Он не включён в архивы. У отладочного APK другая подпись.

Для проверки исходных данных после scripts/mac.sh и настройки Python можно выполнить команды ниже. Понадобятся ffmpeg, pdftoppm и системные шрифты Arial для A4. Скрипт Studio обновляет эталонные изображения. Скрипт эмулятора использует тестовый AVD VoiceQR и виртуальную камеру.

```bash
scripts/test-studio.sh
.work/venv/bin/python scripts/sheets.py
scripts/test.sh --full
scripts/android.sh assembleDebug assembleDebugAndroidTest
scripts/check-emulator.sh
```

Консольная утилита принимает PCM16 mono 8000 Гц и PNG.

```bash
.work/venv/bin/python scripts/voiceqr.py tests/fixtures/story.wav .work/example.png --mode 700
.work/venv/bin/python scripts/voiceqr.py .work/example.png .work/example.wav
```


[Зависимости и лицензии](DEPENDENCIES.md) · [Архитектура](ARCHITECTURE.md) · [Формат кода](../protocol/SPECIFICATION.md) · [Проверки](RESULTS.md) · [Измерения](BENCHMARK.md)
