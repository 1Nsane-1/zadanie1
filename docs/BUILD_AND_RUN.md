# Инструкция по сборке и запуску ProcessWeaver (C++20)

## 1. Требования к окружению (без прав администратора)
- Компилятор с поддержкой C++20: **GCC 12+**, **Clang 15+** или **MSVC 2022**.
- **CMake >= 3.20**, **Git** в `PATH`.
- Локальная библиотека **SQLite 3** (на Linux загружается динамически из `libsqlite3.so.0` или линкуется через `vcpkg`/`find_package(SQLite3)`).
- Все зависимости JSON, CSV, SHA-256, DSL-парсера, Process Miner и DES-симулятора вендорированы в `cpp/include/pw/` и не требуют сетевого доступа при сборке и запуске.

## 2. Сборка через CMake Presets (Linux: GCC / Clang)
```bash
cmake --preset linux-gcc-release
cmake --build --preset linux-gcc-release
ctest --preset linux-gcc-tests
```
Для Clang:
```bash
cmake --preset linux-clang-release
cmake --build --preset linux-clang-release
```

## 3. Сборка на Windows (MSVC 2022 + vcpkg в каталоге пользователя)
```powershell
git clone https://github.com/microsoft/vcpkg $env:USERPROFILE\vcpkg
& $env:USERPROFILE\vcpkg\bootstrap-vcpkg.bat
cmake --preset windows-msvc-release -DCMAKE_TOOLCHAIN_FILE="$env:USERPROFILE\vcpkg\scripts\buildsystems\vcpkg.cmake"
cmake --build --preset windows-msvc-release
```

## 4. Прямая сборка компилятором (одной командой)
```bash
g++ -std=c++20 -O2 -Wall -Wextra -Wpedantic -Icpp/include cpp/src/main.cpp -ldl -lpthread -o cpp/build/processweaver_cli
g++ -std=c++20 -O2 -Wall -Wextra -Wpedantic -DPW_SOURCE_DIR=\"cpp\" -Icpp/include cpp/tests/test_main.cpp -ldl -lpthread -o cpp/build/processweaver_tests
```

## 5. Запуск CLI-анализа, валидации DSL и бенчмарка
```bash
./cpp/build/processweaver_tests
./cpp/build/processweaver_cli --analyze --project stable_core --export-html reports/stable_core.html --manifest-out reports/stable_core_manifest.json
./cpp/build/processweaver_cli --analyze --project rapid_edge --export-html reports/rapid_edge.html --manifest-out reports/rapid_edge_manifest.json
./cpp/build/processweaver_cli --benchmark --project stable_core
./cpp/build/processweaver_cli --parse-dsl --dsl data/configs/process_tobe.pw
```
База данных автоматически создаётся в `~/.local/share/ProcessWeaver/processweaver.db` (или `%APPDATA%\ProcessWeaver\processweaver.db`).
