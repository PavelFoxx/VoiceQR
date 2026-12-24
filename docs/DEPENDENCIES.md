# Компоненты VoiceQR 1.7

## Общая библиотека

|Компонент|Зафиксированный исходный код|Использование и лицензия|
|---|---|---|
|Codec2 2.0.0|[e39d3f90b64ab2273fc292034e23a773ad026355](https://github.com/drowe67/codec2/tree/e39d3f90b64ab2273fc292034e23a773ad026355)|Динамическая библиотека для пяти режимов. [LGPL 2.1](../native/codec2/COPYING), [уведомления вложенных компонентов](licenses/Codec2-ThirdParty.txt)|
|JAB Code|[3b56eef72436c88fc8538dc4d63920e058537874](https://github.com/jabcode/jabcode/tree/3b56eef72436c88fc8538dc4d63920e058537874)|Статическая часть VoiceQR Core. [MIT Fraunhofer SIT в выбранной ревизии](../native/jabcode/LICENSE)|
|[OpenCORE AMR 0.1.6](https://deb.debian.org/debian/pool/main/o/opencore-amr/)|opencore-amr_0.1.6.orig.tar.gz, SHA-256 в CMakeLists.txt|Статическая компоновка AMR-NB, режимы 4,75–7,4 кбит/с. [Apache 2.0](licenses/OpenCORE-AMR.txt)|
|Ogg Opus|Xiph.Org, libopus 1.6.1, libogg 1.3.6 и opusfile 0.12|Статическая компоновка, чтение из памяти. [Opus](licenses/Opus.txt), [Ogg](licenses/Ogg.txt), [opusfile](licenses/Opusfile.txt). CMake сверяет SHA-256 исходных архивов.|

В каталоге native размещены используемые исходники, заголовки и таблицы. Сборка не обращается к изменяемым веткам Git. Скрипт prepare.sh запускает генератор таблиц Codec2 на компьютере сборки. В JAB Code добавлены последовательные сегменты Byte, расчёт вместимости, расширенные палитры 16–256 цветов, калибровка RGB и разреженное представление проверок LDPC, декодирование с учётом надёжности битов, накопление кадров и расширение размера до 512 × 512. Внесены проверки размеров и метаданных, обработка однотонных каналов и освобождение памяти, ограничено чтение присоединённых символов. Дополнительная обработка геометрии и листов находится в native/voiceqr-core. При замене библиотек перенесите изменения и заново проверьте совместимость.

Для передачи сборок сохраняйте тексты лицензий и уведомления. Для каждой версии сохраняйте доступ к соответствующим исходникам и скриптам сборки. На странице релиза они доступны в архиве Source code. В Windows он также включён в поставку как Source.zip. По условиям [LGPL 2.1, раздел 6](https://opensource.org/license/lgpl-2-1) сохраняется возможность модификации, замены и отладки модификаций Codec2. В Windows можно заменить совместимую codec2.dll рядом с EXE. Для macOS повторно подпишите свою пересобранную копию приложения. Для Android пересоберите APK со своей версией libcodec2.so и подпишите собственным ключом. Закрытые ключи в поставку не входят.

## Windows x64

- .NET SDK 10.0.400, runtime и WPF 10.0.11. Включены в [автономную сборку](https://learn.microsoft.com/en-us/dotnet/core/deploying/single-file/overview) для win-x64. Тексты Microsoft MIT и уведомления копируются из пакетов NuGet.
- [NAudio.WinMM 2.2.1](https://www.nuget.org/packages/NAudio.WinMM/2.2.1), [NAudio.Wasapi 2.2.1](https://www.nuget.org/packages/NAudio.Wasapi/2.2.1) и NAudio.Core 2.2.1, MIT, Mark Heath. Запись и вывод через WinMM, импорт через WAV и локальный Media Foundation.
- [PDFsharp-WPF 6.2.4](https://www.nuget.org/packages/PDFsharp-WPF/6.2.4), MIT, empira. Печать PDF с отключённой интерполяцией. Транзитивные пакеты Microsoft.Extensions.Logging.Abstractions 8.0.3 и DependencyInjection.Abstractions 8.0.2. Версии и хеши зафиксированы в [packages.lock.json](../apps/windows/packages.lock.json).
- [LLVM-MinGW 20261215](https://github.com/mstorsjo/llvm-mingw/releases/tag/20261215), Clang 23.1.8, UCRT, x86_64. C++ runtime статически скомпонован с DLL. Текст лицензии LLVM с исключениями включён в папку Licenses. Инструменты сборки в архив приложений не входят.

## Mac и Android

- macOS 26.7.3 Intel, цель macOS 14+, Swift 6.3.3 в режиме Swift 5, CMake 4.4.3. Используются системные SwiftUI, AppKit, AVFoundation, Accelerate и PDFKit.
- Java Corretto 17.0.21, Gradle 8.11.1, Android Gradle Plugin 8.9.2, Kotlin 2.1.20, compile/target 35, min 26, build-tools 35.0.0, platform-tools 37.0.3, NDK 28.2.13676358, CMake 3.22.1. [Условия Android SDK](https://developer.android.com/studio/terms). Инструменты и образ AVD в дистрибутив не включены.
- Compose BOM 2025.04.01, Activity 1.10.1, Lifecycle 2.8.7, [CameraX 1.4.2](https://developer.android.com/media/camera/camerax/analyze), AndroidX runner 1.6.2 и тестовый JUnit 1.2.1. См. [конфигурацию Gradle](../apps/android/app/build.gradle.kts), [Apache 2.0](licenses/Apache-2.0.txt) и [уведомления NDK](licenses/NDK-LLVM.txt).
- Для цифровых проверок использованы Python 3.13, [зафиксированные Python-пакеты](../tests/requirements.txt), FFmpeg 9.0.1 и Poppler 26.11.0. Они не требуются пользователю приложений.
- Образцы русской речи подготовлены системным синтезатором macOS для локальной проверки. Движок и голосовая модель в приложение не входят. Для публичного выпуска подготовьте собственную запись либо проверьте права на распространение демонстрационного аудио.
