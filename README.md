# ProcessWeaver — локальная система реконструкции процесса разработки и проверки соответствия (ТРПО, гр. 122ИСП)

Локальное приложение на **C++20** (с веб-интерфейсом на React/Express), которое по истории Git-репозиториев и экспортам задач (JSON/CSV) восстанавливает фактический процесс разработки (`As-Is`), сравнивает его с целевой моделью на собственном `To-Be DSL`, выявляет нарушения SLA/ролей/структуры, проводит дискретно-событийные `what-if` симуляции и формирует отчёты в HTML/PDF и `manifest.json`.

## Структура репозитория
- `cpp/` — ядро на C++20 (`CMakeLists.txt`, `CMakePresets.json`, `vcpkg.json`, `include/pw/*`, `src/main.cpp`, `tests/test_main.cpp`).
- `data/configs/` — `roles.json`, `modules.json`, `process_tobe.pw`.
- `data/issues/` — экспорты задач проектов `stable_core` и `rapid_edge` (JSON + CSV с UTF-8 BOM).
- `scripts/seed_datasets.py` — детерминированный генератор локальных Git-репозиториев `data/repos/stable_core`, `data/repos/rapid_edge` и тестовой фикстуры `cpp/tests/fixtures/sample_repo`.
- `docs/` — документация ТРПО (`SRS.md`, `ARCHITECTURE_UML.md`, `DATABASE_ER.md`, `ALGORITHMS.md`, `TEST_AND_BENCHMARK_REPORT.md`, `BUILD_AND_RUN.md`).
- `reports/` — сгенерированные HTML-отчёты и `manifest.json`.
- `src/` и `server.ts` — локальный веб-интерфейс и REST-слой над `processweaver_cli`.

## Быстрый старт после клонирования
1. Восстановите локальные Git-репозитории (фиксированные коммиты и теги):
   ```bash
   python3 scripts/seed_datasets.py
   ```
2. Соберите ядро C++20 и запустите 34 автотеста:
   ```bash
   cmake --preset linux-gcc-release
   cmake --build --preset linux-gcc-release
   ctest --preset linux-gcc-tests --output-on-failure
   ```
3. (Опционально) Запустите веб-интерфейс локально:
   ```bash
   npm install
   npm run dev
   ```
