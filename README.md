# Dimobox HR Redux

**Beta 42 · предварительная сборка**  [Android ARM64](https://github.com/Dimobox-official/DimoboxHRRedux/releases/download/beta42-android/DimoboxHRRedux_beta42_arm64_debug.apk) · [Все платформы](https://github.com/Dimobox-official/DimoboxHRRedux/releases/tag/beta42-android) · [Погода, джип и обзор персонажа](BETA42.md)

**Beta 41 · предварительная сборка**  [Android ARM64](https://github.com/Dimobox-official/DimoboxHRRedux/releases/download/beta41-android/DimoboxHRRedux_beta41_arm64_debug.apk) · [Все платформы](https://github.com/Dimobox-official/DimoboxHRRedux/releases/tag/beta41-android) · [Физика предметов, Flatgrass и управление](BETA41.md)

[Скачать Beta 40 для Android ARM64](https://github.com/Dimobox-official/DimoboxHRRedux/releases/download/beta40-android/DimoboxHRRedux_beta40_arm64_debug.apk) · [Песочница и сохранения](BETA40.md) · [Проверка глав](ROUTES40.md) · [Выбор папки и настройки графики](BETA39.md)

В ветке доступны [результаты проверки Beta 37](BETA37.md), [Dimobox Studio и пять бенчмарков](DimoboxEngine/README.md), [сборка SDL для Linux и macOS](desktop/README.md). Готовая браузерная версия Studio собирается задачей Build Dimobox Studio в GitHub Actions. Для ручной сборки в каталоге DimoboxEngine выполните `npm ci`, затем `npm run dist`.

Неофициальный фан-порт Hard Reset Redux для Windows, VR (OpenXR) и Android на собственном движке C++. Автор движка и порта — **Dimobox**. Оригинальную игру разработала Flying Wild Hog.

Исходники порта опубликованы **14 декабря 2026 года**. Для запуска кампании нужна своя установленная копия Hard Reset Redux. Движок читает данные из этой копии. Архивы игры, извлечённые текстуры, уровни, музыка и исполняемые файлы оригинала в исходный репозиторий не входят.

## Сборка Windows и VR

Нужны Visual Studio с C++ и CMake 3.20 или новее. Из корня репозитория:

    cmake -S pc -B build -A x64
    cmake --build build --config Release

CMake скачает загрузчик OpenXR 1.1.65 из официального репозитория Khronos и проверит SHA‑256. Для сборки без сети можно передать путь к уже распакованному пакету через -DHR_OPENXR_SDK=путь.

Запускайте DimoboxHRRedux.exe из build/Release с параметром -data "путь к установленной игре". В папке игры должны лежать pc_arch_*.bin. Для VR запустите приложение с дополнительным параметром -vr и настроенным OpenXR runtime.

## Сборка Android

Нужны JDK 17, Android SDK 34, NDK 26.1.10909125 и CMake 3.22.1. Настройте ANDROID_HOME или локальный local.properties, затем запустите:

    .\gradlew.bat assembleDebug

APK появится в app/build/outputs/apk/debug/. Приложение предложит выбрать папку с вашими архивами игры. Для запуска требуются pc_arch_level2.bin и pc_arch_scripts.bin. Архивы нужных уровней хранятся рядом.

## Авторство

Сохраняйте указание **«Автор движка и порта — Dimobox»** и уведомление об авторских правах. Собственный код порта доступен по [MIT](LICENSE). Условия сторонних компонентов перечислены в [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).

## English

Dimobox HR Redux is an unofficial fan port built on Dimobox's own engine for Windows, OpenXR and Android. The port source was published on December 14, 2026. A legitimately obtained copy of the original game is needed for campaign data. Credit Dimobox as the author of the engine and port, and retain the license notices.
