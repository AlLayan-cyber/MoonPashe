# TEST_MATRIX: И-1 / И-2 на контрольных парах

**Стенд:** v2.7 `e076319`; данные и TA-прогоны: коммит `87dc6d0`. Пороги диагностики предварительные (`IMPLEMENTATION_REPORT_I1_I2.md`, раздел 3).
**Источник вердикта:** w1–w3 — **сам плагин** (стадия TA, окна 0 / середина / конец, по 5.6 с); «song» — **эмуляция** текущей логики по всей песне (сам плагин так не анализирует).
**Жирным** — статус изменён диагностикой. Колонка групп — при min = 3.

## 1. Статусы

| кейс | категория | область | вердикт до (источник) | min=2 | min=3 | min=5 | группы (надёжные / ненадёжные) |
|---|---|---|---|---|---|---|---|
| bruhti_kick_bass | К2/К4 конфликт по нотам | w1 | Result (плагин) | **INSUFFICIENT_DATA** | **INSUFFICIENT_DATA** | **INSUFFICIENT_DATA** | гасит, мало данных: C2; ухудшено поправкой, мало данных: F#1 |
| bruhti_kick_bass | К2/К4 конфликт по нотам | w2 | NoSafeImprovement (плагин) | **INSUFFICIENT_DATA** | **INSUFFICIENT_DATA** | **INSUFFICIENT_DATA** | гасит, мало данных: B1 |
| bruhti_kick_bass | К2/К4 конфликт по нотам | w3 | AlreadyAligned (плагин) | AlreadyAligned | AlreadyAligned | AlreadyAligned | — |
| bruhti_kick_bass | К2/К4 конфликт по нотам | song | NoSafeImprovement (эмуляция) | **NOTE_CONFLICT** | **INSUFFICIENT_DATA** | **INSUFFICIENT_DATA** | гасит, мало данных: B1, C2 |
| bruhti_kick_tuba | К1 (слабый пример) | w1 | AlreadyAligned (плагин) | AlreadyAligned | AlreadyAligned | AlreadyAligned | — |
| bruhti_kick_tuba | К1 (слабый пример) | w2 | AlreadyAligned (плагин) | AlreadyAligned | AlreadyAligned | AlreadyAligned | — |
| bruhti_kick_tuba | К1 (слабый пример) | w3 | AlreadyAligned (плагин) | AlreadyAligned | AlreadyAligned | AlreadyAligned | — |
| bruhti_kick_tuba | К1 (слабый пример) | song | AlreadyAligned (эмуляция) | AlreadyAligned | AlreadyAligned | AlreadyAligned | — |
| k3_bass_early2 | k0/b0 бас −2 мс | w1 | AlreadyAligned (плагин) | AlreadyAligned | AlreadyAligned | AlreadyAligned | — |
| k3_bass_early2 | k0/b0 бас −2 мс | w2 | AlreadyAligned (плагин) | AlreadyAligned | AlreadyAligned | AlreadyAligned | — |
| k3_bass_early2 | k0/b0 бас −2 мс | w3 | WaitingForAudio (плагин) | WaitingForAudio | WaitingForAudio | WaitingForAudio | — |
| k3_bass_early2 | k0/b0 бас −2 мс | song | AlreadyAligned (эмуляция) | AlreadyAligned | AlreadyAligned | AlreadyAligned | — |
| k3_bass_early5 | k0/b0 бас −5 мс | w1 | AlreadyAligned (плагин) | AlreadyAligned | AlreadyAligned | AlreadyAligned | — |
| k3_bass_early5 | k0/b0 бас −5 мс | w2 | AlreadyAligned (плагин) | AlreadyAligned | AlreadyAligned | AlreadyAligned | — |
| k3_bass_early5 | k0/b0 бас −5 мс | w3 | WaitingForAudio (плагин) | WaitingForAudio | WaitingForAudio | WaitingForAudio | — |
| k3_bass_early5 | k0/b0 бас −5 мс | song | AlreadyAligned (эмуляция) | AlreadyAligned | AlreadyAligned | AlreadyAligned | — |
| k3_bass_inverted | k0/b0 инверсия | w1 | AlreadyAligned (плагин) | AlreadyAligned | AlreadyAligned | AlreadyAligned | — |
| k3_bass_inverted | k0/b0 инверсия | w2 | AlreadyAligned (плагин) | AlreadyAligned | AlreadyAligned | AlreadyAligned | — |
| k3_bass_inverted | k0/b0 инверсия | w3 | WaitingForAudio (плагин) | WaitingForAudio | WaitingForAudio | WaitingForAudio | — |
| k3_bass_inverted | k0/b0 инверсия | song | AlreadyAligned (эмуляция) | AlreadyAligned | AlreadyAligned | AlreadyAligned | — |
| k3_bass_m3 | k0/b0 бас −3 мс | w1 | AlreadyAligned (плагин) | AlreadyAligned | AlreadyAligned | AlreadyAligned | — |
| k3_bass_m3 | k0/b0 бас −3 мс | w2 | AlreadyAligned (плагин) | AlreadyAligned | AlreadyAligned | AlreadyAligned | — |
| k3_bass_m3 | k0/b0 бас −3 мс | w3 | WaitingForAudio (плагин) | WaitingForAudio | WaitingForAudio | WaitingForAudio | — |
| k3_bass_m3 | k0/b0 бас −3 мс | song | AlreadyAligned (эмуляция) | AlreadyAligned | AlreadyAligned | AlreadyAligned | — |
| k3_clean | эталон «0» (k0/b0) | w1 | AlreadyAligned (плагин) | AlreadyAligned | AlreadyAligned | AlreadyAligned | — |
| k3_clean | эталон «0» (k0/b0) | w2 | AlreadyAligned (плагин) | AlreadyAligned | AlreadyAligned | AlreadyAligned | — |
| k3_clean | эталон «0» (k0/b0) | w3 | WaitingForAudio (плагин) | WaitingForAudio | WaitingForAudio | WaitingForAudio | — |
| k3_clean | эталон «0» (k0/b0) | song | AlreadyAligned (эмуляция) | AlreadyAligned | AlreadyAligned | AlreadyAligned | — |
| k3_kick_late3 | k0/b0 бочка +3 мс | w1 | AlreadyAligned (плагин) | AlreadyAligned | AlreadyAligned | AlreadyAligned | — |
| k3_kick_late3 | k0/b0 бочка +3 мс | w2 | AlreadyAligned (плагин) | AlreadyAligned | AlreadyAligned | AlreadyAligned | — |
| k3_kick_late3 | k0/b0 бочка +3 мс | w3 | WaitingForAudio (плагин) | WaitingForAudio | WaitingForAudio | WaitingForAudio | — |
| k3_kick_late3 | k0/b0 бочка +3 мс | song | AlreadyAligned (эмуляция) | AlreadyAligned | AlreadyAligned | AlreadyAligned | — |
| moon_kick_bass | К2 намеренная противофаза | w1 | NoStableSolution (плагин) | **INSUFFICIENT_DATA** | **INSUFFICIENT_DATA** | **INSUFFICIENT_DATA** | гасит, мало данных: A1 |
| moon_kick_bass | К2 намеренная противофаза | w2 | AlreadyAligned (плагин) | **INSUFFICIENT_DATA** | **INSUFFICIENT_DATA** | **INSUFFICIENT_DATA** | гасит, мало данных: A1 |
| moon_kick_bass | К2 намеренная противофаза | w3 | Result (плагин) | **INSUFFICIENT_DATA** | **INSUFFICIENT_DATA** | **INSUFFICIENT_DATA** | ухудшено поправкой, мало данных: G1 |
| moon_kick_bass | К2 намеренная противофаза | song | NoSafeImprovement (эмуляция) | **INSUFFICIENT_DATA** | **INSUFFICIENT_DATA** | **INSUFFICIENT_DATA** | гасит, мало данных: A1 |
| s808_bass_m11 | 808 −11 мс, известный ответ, слышно | w1 | NoSafeImprovement (плагин) | NoSafeImprovement | NoSafeImprovement | NoSafeImprovement | — |
| s808_bass_m11 | 808 −11 мс, известный ответ, слышно | w2 | AlreadyAligned (плагин) | AlreadyAligned | AlreadyAligned | AlreadyAligned | — |
| s808_bass_m11 | 808 −11 мс, известный ответ, слышно | w3 | Result (плагин) | **NOTE_CONFLICT** | **NOTE_CONFLICT** | **INSUFFICIENT_DATA** | ухудшено поправкой, надёжно: G#1 |
| s808_bass_m11 | 808 −11 мс, известный ответ, слышно | song | AlreadyAligned (эмуляция) | AlreadyAligned | AlreadyAligned | AlreadyAligned | — |
| s808_clean | эталон «0» (808) | w1 | NoSafeImprovement (плагин) | NoSafeImprovement | NoSafeImprovement | NoSafeImprovement | — |
| s808_clean | эталон «0» (808) | w2 | NoStableSolution (плагин) | **INSUFFICIENT_DATA** | **INSUFFICIENT_DATA** | **INSUFFICIENT_DATA** | гасит, мало данных: G1 |
| s808_clean | эталон «0» (808) | w3 | NoSafeImprovement (плагин) | NoSafeImprovement | NoSafeImprovement | NoSafeImprovement | — |
| s808_clean | эталон «0» (808) | song | NoSafeImprovement (эмуляция) | **INSUFFICIENT_DATA** | **INSUFFICIENT_DATA** | **INSUFFICIENT_DATA** | гасит, мало данных: G1 |

Файлы: `diag/out_e076319/diag_matrix.csv` (все сочетания с объяснениями), `diag/out_e076319/diag_groups.csv` (группы: n, n_eff, индекс, выигрыш, устойчивость ±2 мс, изменение плагином).

## 2. Звук: побитовое совпадение

Стадия TA повторена исполняемым файлом v2.7 на тех же входах. Каждая пара даёт 8 WAV: исходник баса и суммы, T1_w1–w3 бас и сумма.

| кейс | предыдущий прогон | одинаковых / разных WAV |
|---|---|---|
| bruhti_kick_bass | `2026-11-29_2231_kit-a536fd79_TA_bruhti_kick_bass` | 8 / 0 |
| moon_kick_bass | `2026-11-30_kit-388d4514_TA_moon_kick_bass` | 8 / 0 |
| s808_clean | `2026-12-01_kit-388d4514_TA_s808_clean` | 8 / 0 |
| s808_bass_m11 | `2026-12-01_kit-388d4514_TA_s808_bass_m11` | 8 / 0 |
| k3_clean | `2026-12-01_kit-388d4514_TA_k3_clean` | 8 / 0 |
| k3_bass_inverted | `2026-12-01_kit-388d4514_TA_k3_bass_inverted` | 8 / 0 |
| k3_bass_early5 | `2026-12-01_kit-388d4514_TA_k3_bass_early5` | 8 / 0 |
| k3_kick_late3 | `2026-12-01_kit-388d4514_TA_k3_kick_late3` | 8 / 0 |
| k3_bass_early2 | `2026-12-01_kit-388d4514_TA_k3_bass_early2` | 8 / 0 |
| k3_bass_m3 | `2026-12-01_kit-388d4514_TA_k3_bass_m3` | 8 / 0 |
| bruhti_kick_tuba | `2026-11-29_673802c_TA_bruhti_kick_tuba` | 8 / 0 |
| **итого** | | **88 / 0** |

Диагностика работает поверх готовых измерений и звук не рендерит. Плагин не менялся (`source/` = `main`).

## 3. Требования задания

| требование | результат |
|---|---|
| BRUHTI: известные конфликтующие группы | B1, C2 найдены как гасящие (−2.1…−2.9 дБ, поправка до +4.6 дБ); n_eff = 2 → NOTE_CONFLICT при min = 2, INSUFFICIENT_DATA при min ≥ 3 |
| «Танцы на Луне»: не AlreadyAligned при проблеме в нотах | окно 2: AlreadyAligned → INSUFFICIENT_DATA (A1); статус «уже выровнено» больше не выдаётся |
| 808 −11 мс | статус по суммированию не меняется (проблема P-6 не видна в низу); поправка плагина в окне 3 помечена как вредящая G#1 |
| чистая k0/b0: нет ложного NOTE_CONFLICT | ✓ без изменений во всех окнах и минимумах |
| недостаточно данных → не уверенный вывод | ✓ все случаи с n_eff ниже минимума → INSUFFICIENT_DATA (в том числе 808 «0», группа G1 из одного удара) |
| устойчивость ±2 мс | у всех найденных гасящих групп класс одинаков при −2 / 0 / +2 мс |
