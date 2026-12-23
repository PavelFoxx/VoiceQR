# Сборка VoiceQR

## Сборка из корня проекта на Intel Mac

Нужны Xcode Command Line Tools, CMake и для сборки Windows .NET SDK 10.0.302. Первая загрузка инструментов и пакетов требует сети. Сборка Windows на Mac использует LLVM-MinGW и зафиксированные NuGet-пакеты. Публикация создаёт ZIP с двумя DLL и автономным WPF-приложением.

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
