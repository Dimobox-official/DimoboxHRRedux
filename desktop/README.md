# Dimobox HR Redux · Linux и macOS

Экспериментальная сборка общего движка на SDL2. Нужны компилятор C++17, CMake 3.20+, zlib и SDL2 2.0.14+. Для Ubuntu подойдут пакеты `build-essential cmake libsdl2-dev zlib1g-dev`. Для macOS нужны инструменты разработчика Xcode, CMake и `brew install sdl2`. Если Homebrew установлен отдельно, передайте CMake `-DCMAKE_PREFIX_PATH="$(brew --prefix sdl2)"`.

Из корня проекта выполните

```sh
cmake -S desktop -B build-desktop -DCMAKE_BUILD_TYPE=Release
cmake --build build-desktop --parallel 2
./build-desktop/DimoboxHRRedux --check-gl
./build-desktop/DimoboxHRRedux -data "/path/to/Hard Reset Redux" -window +map level2
```

Команда `--check-gl` создаёт скрытый контекст OpenGL 3.3 core на Linux или 4.1 core на macOS, компилирует шейдеры через общий код, рисует треугольник и проверяет пиксель. Для неё достаточно графического окружения без файлов игры. В Linux без монитора можно использовать `xvfb-run -a env LIBGL_ALWAYS_SOFTWARE=1 ./build-desktop/DimoboxHRRedux --check-gl` с установленным Mesa.

Укажите в `-data` каталог собственной установки с `pc_arch_level2.bin` и остальными архивами. Без `+map` открывается меню. F11 или Alt+Enter переключают полный экран. Сохраняйте каталог `assets` рядом с бинарником. Ролики автоматически пропускаются. Доступны клавиатура, мышь и стереозвук SDL. Контроллеры и VR не реализованы.

Профиль по умолчанию создаёт SDL_GetPrefPath для Dimobox/HRRedux. Путь печатается при запуске. Для отдельного профиля передайте `-save "/path/to/profile"`. Там находятся настройки `menu.cfg`, журналы `run_*.log` и копии предыдущих настроек в `history/*.cfg`. Для восстановления при закрытой игре скопируйте выбранный файл из истории в `menu.cfg`. История содержит только настройки. Прогресс кампании этот адаптер не записывает.
