# EXP-003: S-2 — выбор поправки TRACK ALIGN по атаке и времени удара

**Ветка:** `exp/003-s2-candidate-selection` (от `exp/002-real-audio-validation`, исходный коммит `caf75ee`).
**Статус:** измерения готовы; слепые серии подготовлены и ждут владельца. Production DSP (`source/`) не менялся.

- Отчёт: `S2_RESEARCH_REPORT.md`
- Таблицы: `summary_tables.md` (T1–T10)
- Данные: `S2_DECISION_TABLE.csv` (решение каждой стратегии в каждом окне), `S2_METRICS.csv` (признаки по каждому удару для каждой выбранной поправки)
- Сырые результаты прогона: `results_f98c4ba/`; самопроверка: `selftest_f98c4ba/`
- WAV и SHA-256: `WAV_SHA256.csv` (сами WAV хранятся только локально)
- Код: `S2.h`, `S2Main.cpp` (цель `MoonPhaseS2`), `s2_analyze.py`, `make_listening.py`, `wav_sha256.py`
- Воспроизведение: раздел 10 отчёта
