# EXP-002: стенд для проверки на реальном аудио

**Задача:** TASK-002, протокол `AI_COLLABORATION/REAL_AUDIO_VALIDATION/PROTOCOL.md` (в `main`).
**Этап 1, сейчас:** проверка самого стенда на синтетике с известным ответом. Это проверка измерительного прибора, а не MOON PHASE.
**Этап 2, после независимого ревью стенда:** прогон на реальном аудио.
**Production:** не меняется. Стенд только подключает классы плагина и подаёт звук через настоящий `MoonPhaseAudioProcessor`.

## Файлы

| файл | что |
|---|---|
| `Bench.h` | БПФ, эталонные преобразования (задержка, поворот фазы, all-pass 1-го порядка, «колокол»), генераторы, метрики M1–M8 |
| `Criteria.h` | метрики пары, правила вердиктов (разделы 4.1–4.4 протокола, M10), таблица порогов `Thresholds` |
| `ValidateMain.cpp` | `selftest`, `mutants`, прогон через хост-подобный рендер (`renderThrough`), режим `run` для реального аудио |
| `BENCH_REPORT.md` | отчёт о проверке стенда |
| `results_dev1/` | первый прогон, во время разработки (до исправлений); сохранён как есть |
| `results_v1/` | прогон v1 (390 проверок, 1 открытая; 2 из 11 мутантов выжили) |
| `results_v2/` | итоговый прогон v2: `selftest_results.csv`, `signals.csv`, `stat/`, `mutants/`, `SHA256SUMS.txt`, распечатки |
| `SuitesV2.h`, `BenchExtra.h` | наборы R и W, режим `stat`; SHA-256, эталоны без БПФ, `perHitChange` |
| `tables.py` | таблицы отчёта из CSV |

WAV синтетических сигналов (`results_v1/signals/`) в Git не попадают. Они восстанавливаются из seed, а их хэши лежат в `signals.csv`.

## Как воспроизвести

```
git checkout exp/002-real-audio-validation
cmake -S . -B build
cmake --build build --config Release --target MoonPhaseValidate
cd AI_COLLABORATION/EXPERIMENTS/EXP-002_real-audio-validation
<build>/MoonPhaseValidate_artefacts/Release/MoonPhaseValidate selftest results_v2 --save-signals
<build>/MoonPhaseValidate_artefacts/Release/MoonPhaseValidate mutants  results_v2/mutants
<build>/MoonPhaseValidate_artefacts/Release/MoonPhaseValidate stat     results_v2/stat
```

Повторяемость: второй прогон `selftest` в другую папку должен дать побайтово тот же `selftest_results.csv`.

Реальное аудио (только после ревью стенда):

```
MoonPhaseValidate run <папка с кейсами> <папка прогона>
```

В каждой папке кейса лежит `case.txt` со строками `kick=<файл>`, `bass=<файл>`, `stereo=<файл>` (любое подмножество).
