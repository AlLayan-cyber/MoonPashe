# Практическое тестирование реальных WAV на Windows

**Протокол:** `PROTOCOL.md`, версия 1.3.1. **Стенд:** `MoonPhaseValidate` v2.3, коммит `2051608`, ветка `exp/002-real-audio-validation`. **Production DSP не меняется.**

Порядок этапов: **TA** (TRACK ALIGN без FOLLOW) → **FOLLOW** (отдельно) → STEREO (после закрытия Р-7…Р-9 протокола). Результаты этапов не смешиваются. Вывод по одному удачному примеру не делается.

---

## 1. Что готовит владелец

### 1.1 Экспорт из DAW

| | |
|---|---|
| формат | WAV, 24 bit или 32 float |
| частота | как в проекте (лучше 48 кГц), одинаковая у всех дорожек кейса |
| длина | 20–60 с (минимум 12 с) |
| синхронность | Kick и Bass **из одного проекта, с одной стартовой точки, одной длины** (экспорт стемов одним действием) |
| обработка | как в миксе, без мастер-шины, без нормализации, без фейдов на краях |

### 1.2 Какие пары нужны

Разнообразие важнее количества. Желательно:
- **заведомо хорошие** пары, ≥ 3: алгоритм должен их не трогать;
- **заведомо конфликтные**, ≥ 3: перевёрнутая полярность, бас поздно, саб пропадает на ударе;
- пары с **меняющимися нотами и глайдами** баса, ≥ 2: это для этапа FOLLOW;
- для этапа STEREO позже: стерео-бас или стерео-шина, в том числе нарочно широкие.

### 1.3 Заведение кейса

Одна команда на кейс. Файлы копируются, оригиналы не трогаются:

```powershell
cd C:\AI_BRAIN\MOON_PHASE\AI_COLLABORATION\REAL_AUDIO_VALIDATION
```

```powershell
powershell -ExecutionPolicy Bypass -File tools\new_case.ps1 -Name song01_kick_bass -Kick "D:\stems\song01\kick.wav" -Bass "D:\stems\song01\bass.wav"
```

- Имя кейса: латиница, цифры, `_` или `-`. Существующий кейс не перезаписывается.
- Скрипт пишет `input\<имя>\case.txt` и пересчитывает `input\manifest.csv` с SHA-256.
- Можно и проще: прислать мне пути к файлам или ZIP, кейс заведу я.

### 1.4 Метки (вслепую)

Своё мнение о каждой паре (хорошая / конфликтная / не знаю, и что слышно) пришлите **отдельно** или запишите в `input\labels.txt`. Я открываю метки **только после** того, как метрики посчитаны и записаны коммитом.

---

## 2. Что делаю я (или кто угодно по этим командам)

Сборка, один раз:

```powershell
cd C:\AI_BRAIN\MOON_PHASE
```

```powershell
git checkout exp/002-real-audio-validation
```

```powershell
cmake --build build --config Release --target MoonPhaseValidate
```

Этап **TA** на одном кейсе. Папка прогона: `runs\<дата>_<sha стенда>_TA`:

```powershell
build\MoonPhaseValidate_artefacts\Release\MoonPhaseValidate.exe run AI_COLLABORATION\REAL_AUDIO_VALIDATION\input AI_COLLABORATION\REAL_AUDIO_VALIDATION\runs\2026-11-30_2051608_TA --stage TA --case song01_kick_bass
```

Разбор по нотам:

```powershell
python -I AI_COLLABORATION\REAL_AUDIO_VALIDATION\tools\per_hit_notes.py AI_COLLABORATION\REAL_AUDIO_VALIDATION\runs\2026-11-30_2051608_TA\song01_kick_bass T1_w1
```

Этап **FOLLOW**, отдельно, в своей папке:

```powershell
build\MoonPhaseValidate_artefacts\Release\MoonPhaseValidate.exe run AI_COLLABORATION\REAL_AUDIO_VALIDATION\input AI_COLLABORATION\REAL_AUDIO_VALIDATION\runs\2026-11-30_2051608_FOLLOW --stage FOLLOW --case song01_kick_bass
```

```powershell
python -I AI_COLLABORATION\REAL_AUDIO_VALIDATION\tools\per_hit_notes.py AI_COLLABORATION\REAL_AUDIO_VALIDATION\runs\2026-11-30_2051608_FOLLOW\song01_kick_bass T2_follow
```

Без `--case` этап выполняется для всех кейсов из `input`.

Порядок работы по каждому прогону:
1. Прогон.
2. Коммит метрик: CSV, JSON, лог; WAV не коммитятся.
3. Только после этого открываю метки.
4. Отчёт `reports\REPORT_<дата>_<sha>_<этап>.md` из пяти разделов (протокол, раздел 10):
   - объективные измерения;
   - побочные изменения (три оси);
   - музыкальная оценка (ваша);
   - ограничения;
   - рекомендации.

Если найдена проблема плагина: доказательство и воспроизводимость → регрессионный тест в ветке эксперимента → предложение. DSP не меняю.

---

## 3. Что получает владелец для прослушивания

В папке прогона `runs\…\<кейс>\` (только локально):

| этап | файлы |
|---|---|
| TA | `in_sum.wav` (исходник), `T1_w1_sum.wav`, `T1_w2_sum.wav`, `T1_w3_sum.wav` (анализ на трёх участках песни); `in_bass.wav` / `T1_w*_bass.wav` |
| FOLLOW | `T2_sum.wav`, `T2_bass.wav`. Сравнивать с `T1_w1_sum.wav` из этапа TA |

Где слушать, отчёт указывает с точностью до удара (`*_per_hit*.csv`: время удара и изменение). Форма для записи впечатлений — `LISTENING_FORM.md`.
**Важно:** набор не слепой и не выровнен по громкости (протокол, Р-2). Для TA громкость баса не меняется, для суммы меняется на M3 (обычно доли дБ).

---

## 4. Что смотреть в результатах

`profile_<этап>.csv`, одна строка на конфигурацию:
- `applied` — применил ли плагин коррекцию (только при статусе Result);
- `SUM_*` — суммирование бочки и баса;
- `TR_*` — транзиенты;
- `SP_*` — спектральные побочные эффекты;
- `v1_verdict` — справочно, не вывод.

Вывод всегда по трём осям (протокол 6.2).
