# EXP-003: таблицы (сгенерировано s2_analyze.py)

## T1. Разброс решений по окнам (5 с, шаг 0.5 с), варианты по умолчанию

| материал | стратегия | окон | разных решений | отказов | поправок | задержки, мс | окон с инверсией | медиана попарного различия эффекта, дБ | доля пар практически одинаковых (< −20 дБ) | доля окон = решению по всему файлу |
|---|---|---|---|---|---|---|---|---|---|---|
| k3b_clean | BASELINE | 20 | 9 | 5 | 15 | -3.27…8.71 | 0 | -1.59 | 0.121 | 0.050 |
| k3b_clean | S2 | 20 | 2 | 14 | 6 | -3.54…0.00 | 0 | -200.00 | 0.558 | 0.700 |
| k3b_clean | HYBRID | 20 | 3 | 12 | 8 | 0.00…9.25 | 3 | -2.71 | 0.416 | 0.600 |
| k3b_inv | BASELINE | 20 | 9 | 5 | 15 | 0.00…15.24 | 0 | -1.42 | 0.147 | 0.000 |
| k3b_inv | S2 | 20 | 7 | 2 | 18 | -5.17…0.00 | 0 | -3.00 | 0.137 | 0.050 |
| k3b_inv | HYBRID | 20 | 3 | 11 | 9 | -11.43…0.00 | 9 | -2.02 | 0.374 | 0.550 |
| k3b_early5 | BASELINE | 20 | 1 | 20 | 0 | 0.00…0.00 | 0 | -200.00 | 1.000 | 1.000 |
| k3b_early5 | S2 | 20 | 2 | 18 | 2 | 0.00…1.09 | 2 | -200.00 | 0.811 | 0.900 |
| k3b_early5 | HYBRID | 20 | 1 | 20 | 0 | 0.00…0.00 | 0 | -200.00 | 1.000 | 1.000 |
| k3b_late5 | BASELINE | 20 | 16 | 1 | 19 | -7.89…4.08 | 0 | 0.90 | 0.021 | 0.000 |
| k3b_late5 | S2 | 20 | 5 | 12 | 8 | -9.80…0.00 | 0 | -1.84 | 0.400 | 0.600 |
| k3b_late5 | HYBRID | 20 | 2 | 15 | 5 | 0.00…0.00 | 5 | -200.00 | 0.605 | 0.750 |
| s808_clean | BASELINE | 19 | 1 | 19 | 0 | 0.00…0.00 | 0 | -200.00 | 1.000 | 1.000 |
| s808_clean | S2 | 19 | 1 | 19 | 0 | 0.00…0.00 | 0 | -200.00 | 1.000 | 1.000 |
| s808_clean | HYBRID | 19 | 1 | 19 | 0 | 0.00…0.00 | 0 | -200.00 | 1.000 | 1.000 |
| s808_bass_m11 | BASELINE | 19 | 2 | 18 | 1 | 0.00…0.00 | 0 | -200.00 | 0.895 | 0.947 |
| s808_bass_m11 | S2 | 19 | 1 | 19 | 0 | 0.00…0.00 | 0 | -200.00 | 1.000 | 1.000 |
| s808_bass_m11 | HYBRID | 19 | 1 | 19 | 0 | 0.00…0.00 | 0 | -200.00 | 1.000 | 1.000 |
| moon_kick_bass | BASELINE | 15 | 4 | 12 | 3 | 0.00…16.00 | 0 | -200.00 | 0.629 | 0.800 |
| moon_kick_bass | S2 | 15 | 3 | 12 | 3 | -0.50…0.25 | 0 | -200.00 | 0.638 | 0.800 |
| moon_kick_bass | HYBRID | 15 | 1 | 15 | 0 | 0.00…0.00 | 0 | -200.00 | 1.000 | 0.000 |
| bruhti_kick_bass | BASELINE | 85 | 15 | 56 | 29 | -5.75…5.00 | 0 | -0.54 | 0.439 | 0.659 |
| bruhti_kick_bass | S2 | 85 | 1 | 85 | 0 | 0.00…0.00 | 0 | -200.00 | 1.000 | 1.000 |
| bruhti_kick_bass | HYBRID | 85 | 1 | 85 | 0 | 0.00…0.00 | 0 | -200.00 | 1.000 | 1.000 |

## T2. Решение по всему файлу (S-3) и его действие на всю песню

| материал | стратегия | статус | поправка | НЧ, дБ | punch, дБ | click, дБ | атака, мс | центр, мс | ранние 30 мс, п.п. | нот лучше / хуже | конфликт нот | ошибка восстановления, дБ | плагин на всём файле |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| k3b_clean | BASELINE | Result | -1.90 ms / rot 0 / norm | 0.517 | -0.315 | 0.169 | -6.259 | 3.353 | -1.72 | 2 / 1 | да | -3.36 | NoStableSolution -4.015 мс / 0°  |
| k3b_clean | S2 | NoStableSolution | 0.00 ms / rot 0 / norm | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 | 0.00 | 0 / 0 | нет | -inf | NoStableSolution -4.015 мс / 0°  |
| k3b_clean | HYBRID | AlreadyAligned | 0.00 ms / rot 0 / norm | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 | 0.00 | 0 / 0 | нет | -inf | NoStableSolution -4.015 мс / 0°  |
| k3b_inv | BASELINE | Result | 0.00 ms / rot 75 / norm | 0.963 | -0.859 | -0.753 | -9.637 | 0.102 | -4.01 | 3 / 0 | нет | 3.69 | NoStableSolution -0.978 мс / 120°  |
| k3b_inv | S2 | Result | -4.90 ms / rot 105 / norm | 0.243 | 0.034 | 2.127 | -0.748 | -0.057 | -0.54 | 0 / 0 | нет | 5.86 | NoStableSolution -0.978 мс / 120°  |
| k3b_inv | HYBRID | AlreadyAligned | 0.00 ms / rot 0 / norm | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 | 0.00 | 0 / 0 | нет | 6.02 | NoStableSolution -0.978 мс / 120°  |
| k3b_early5 | BASELINE | AlreadyAligned | 0.00 ms / rot 0 / norm | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 | 0.00 | 0 / 0 | нет | 3.41 | AlreadyAligned 0.000 мс / 0°  |
| k3b_early5 | S2 | NoStableSolution | 0.00 ms / rot 0 / norm | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 | 0.00 | 0 / 0 | нет | 3.41 | AlreadyAligned 0.000 мс / 0°  |
| k3b_early5 | HYBRID | AlreadyAligned | 0.00 ms / rot 0 / norm | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 | 0.00 | 0 / 0 | нет | 3.41 | AlreadyAligned 0.000 мс / 0°  |
| k3b_late5 | BASELINE | Result | 0.82 ms / rot 165 / norm | 1.609 | -1.412 | 0.050 | -0.998 | 6.134 | -12.58 | 3 / 0 | нет | 2.56 | Result -9.004 мс / 0°  |
| k3b_late5 | S2 | NoStableSolution | 0.00 ms / rot 0 / norm | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 | 0.00 | 0 / 0 | нет | 3.41 | Result -9.004 мс / 0°  |
| k3b_late5 | HYBRID | AlreadyAligned | 0.00 ms / rot 0 / norm | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 | 0.00 | 0 / 0 | нет | 3.41 | Result -9.004 мс / 0°  |
| s808_clean | BASELINE | NoSafeImprovement | 0.00 ms / rot 0 / norm | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 | 0.00 | 0 / 0 | нет | -inf | NoSafeImprovement 2.562 мс / 105°  |
| s808_clean | S2 | AlreadyAligned | 0.00 ms / rot 0 / norm | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 | 0.00 | 0 / 0 | нет | -inf | NoSafeImprovement 2.562 мс / 105°  |
| s808_clean | HYBRID | AlreadyAligned | 0.00 ms / rot 0 / norm | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 | 0.00 | 0 / 0 | нет | -inf | NoSafeImprovement 2.562 мс / 105°  |
| s808_bass_m11 | BASELINE | AlreadyAligned | 0.00 ms / rot 0 / norm | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 | 0.00 | 0 / 0 | нет | 5.70 | NoSafeImprovement 0.613 мс / 60°  |
| s808_bass_m11 | S2 | NoSafeImprovement | 0.00 ms / rot 0 / norm | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 | 0.00 | 0 / 0 | нет | 5.70 | NoSafeImprovement 0.613 мс / 60°  |
| s808_bass_m11 | HYBRID | AlreadyAligned | 0.00 ms / rot 0 / norm | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 | 0.00 | 0 / 0 | нет | 5.70 | NoSafeImprovement 0.613 мс / 60°  |
| moon_kick_bass | BASELINE | NoSafeImprovement | 0.00 ms / rot 0 / norm | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 | 0.00 | 0 / 0 | нет | nan | Result 0.556 мс / 120°  |
| moon_kick_bass | S2 | NoStableSolution | 0.00 ms / rot 0 / norm | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 | 0.00 | 0 / 0 | нет | nan | Result 0.556 мс / 120°  |
| moon_kick_bass | HYBRID | Result | -1.75 ms / rot 30 / inv | 0.533 | 0.092 | -0.081 | 0.000 | 0.151 | 0.07 | 2 / 1 | да | nan | Result 0.556 мс / 120°  |
| bruhti_kick_bass | BASELINE | NoSafeImprovement | 0.00 ms / rot 0 / norm | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 | 0.00 | 0 / 0 | нет | nan | NoSafeImprovement -3.079 мс / 0°  |
| bruhti_kick_bass | S2 | AlreadyAligned | 0.00 ms / rot 0 / norm | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 | 0.00 | 0 / 0 | нет | nan | NoSafeImprovement -3.079 мс / 0°  |
| bruhti_kick_bass | HYBRID | AlreadyAligned | 0.00 ms / rot 0 / norm | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 | 0.00 | 0 / 0 | нет | nan | NoSafeImprovement -3.079 мс / 0°  |

## T3. Решения по окнам: действие каждой поправки на всю песню (медианы по окнам)

| материал | стратегия | НЧ песни, дБ | punch, дБ | click, дБ | центр, мс | окон с конфликтом нот (одна нота лучше, другая хуже) | доля ударов с НЧ хуже на 0.5 дБ | доля ударов с атакой медленнее на 1 мс | окон «отказ» |
|---|---|---|---|---|---|---|---|---|---|
| k3b_clean | BASELINE | +0.60 | -0.64 | +0.27 | +1.98 | 15 из 20 | +0.07 | +0.21 | 5 |
| k3b_clean | S2 | +0.00 | +0.00 | +0.00 | +0.00 | 0 из 20 | +0.00 | +0.00 | 14 |
| k3b_clean | HYBRID | +0.00 | +0.00 | +0.00 | +0.00 | 8 из 20 | +0.00 | +0.00 | 12 |
| k3b_inv | BASELINE | +0.85 | -0.89 | -0.46 | +0.00 | 6 из 20 | +0.00 | +0.04 | 5 |
| k3b_inv | S2 | +0.64 | -0.24 | +1.85 | -0.03 | 0 из 20 | +0.00 | +0.29 | 2 |
| k3b_inv | HYBRID | +0.00 | +0.00 | +0.00 | +0.00 | 0 из 20 | +0.00 | +0.00 | 11 |
| k3b_early5 | BASELINE | +0.00 | +0.00 | +0.00 | +0.00 | 0 из 20 | +0.00 | +0.00 | 20 |
| k3b_early5 | S2 | +0.00 | +0.00 | +0.00 | +0.00 | 0 из 20 | +0.00 | +0.00 | 18 |
| k3b_early5 | HYBRID | +0.00 | +0.00 | +0.00 | +0.00 | 0 из 20 | +0.00 | +0.00 | 20 |
| k3b_late5 | BASELINE | +1.71 | -0.18 | +0.04 | +4.63 | 6 из 20 | +0.00 | +0.64 | 1 |
| k3b_late5 | S2 | +0.00 | +0.00 | +0.00 | +0.00 | 6 из 20 | +0.00 | +0.00 | 12 |
| k3b_late5 | HYBRID | +0.00 | +0.00 | +0.00 | +0.00 | 5 из 20 | +0.00 | +0.00 | 15 |
| s808_clean | BASELINE | +0.00 | +0.00 | +0.00 | +0.00 | 0 из 19 | +0.00 | +0.00 | 19 |
| s808_clean | S2 | +0.00 | +0.00 | +0.00 | +0.00 | 0 из 19 | +0.00 | +0.00 | 19 |
| s808_clean | HYBRID | +0.00 | +0.00 | +0.00 | +0.00 | 0 из 19 | +0.00 | +0.00 | 19 |
| s808_bass_m11 | BASELINE | +0.00 | +0.00 | +0.00 | +0.00 | 1 из 19 | +0.00 | +0.00 | 18 |
| s808_bass_m11 | S2 | +0.00 | +0.00 | +0.00 | +0.00 | 0 из 19 | +0.00 | +0.00 | 19 |
| s808_bass_m11 | HYBRID | +0.00 | +0.00 | +0.00 | +0.00 | 0 из 19 | +0.00 | +0.00 | 19 |
| moon_kick_bass | BASELINE | +0.00 | +0.00 | +0.00 | +0.00 | 2 из 15 | +0.00 | +0.00 | 12 |
| moon_kick_bass | S2 | +0.00 | +0.00 | +0.00 | +0.00 | 0 из 15 | +0.00 | +0.00 | 12 |
| moon_kick_bass | HYBRID | +0.00 | +0.00 | +0.00 | +0.00 | 0 из 15 | +0.00 | +0.00 | 15 |
| bruhti_kick_bass | BASELINE | +0.00 | +0.00 | +0.00 | +0.00 | 29 из 85 | +0.00 | +0.00 | 56 |
| bruhti_kick_bass | S2 | +0.00 | +0.00 | +0.00 | +0.00 | 0 из 85 | +0.00 | +0.00 | 85 |
| bruhti_kick_bass | HYBRID | +0.00 | +0.00 | +0.00 | +0.00 | 0 из 85 | +0.00 | +0.00 | 85 |

## T4. Пары с известным ответом: насколько поправка возвращает эталонный бас (НЧ, окна ударов)

Ошибка восстановления = энергия (исправленный бас − эталонный бас) / энергия эталона, дБ. −inf = точное совпадение. Для «clean» эталон = сам файл, поэтому любая поправка даёт ошибку.

| материал | ответ | лучший кандидат семейства (оракул) | без поправки, дБ | стратегия | по всему файлу, дБ | медиана по окнам, дБ | окон лучше, чем без поправки | окон с ошибкой < −10 дБ |
|---|---|---|---|---|---|---|---|---|
| k3b_clean | owner's reference: no change (blind series preferred bass -4 ms 7 of 9) | 0.00 ms / rot 0 / norm (-inf) | -inf | BASELINE | -3.36 | -0.58 | 0 из 20 | 5 из 20 |
| k3b_clean | owner's reference: no change (blind series preferred bass -4 ms 7 of 9) | 0.00 ms / rot 0 / norm (-inf) | -inf | S2 | -inf | -inf | 0 из 20 | 20 из 20 |
| k3b_clean | owner's reference: no change (blind series preferred bass -4 ms 7 of 9) | 0.00 ms / rot 0 / norm (-inf) | -inf | HYBRID | -inf | -inf | 0 из 20 | 12 из 20 |
| k3b_inv | invert back | 0.00 ms / rot 0 / inv (-inf) | 6.02 | BASELINE | 3.69 | +4.52 | 15 из 20 | 0 из 20 |
| k3b_inv | invert back | 0.00 ms / rot 0 / inv (-inf) | 6.02 | S2 | 5.86 | +5.43 | 18 из 20 | 0 из 20 |
| k3b_inv | invert back | 0.00 ms / rot 0 / inv (-inf) | 6.02 | HYBRID | 6.02 | +6.02 | 9 из 20 | 0 из 20 |
| k3b_early5 | bass +5 ms | 4.08 ms / rot 15 / norm (-32.15) | 3.41 | BASELINE | 3.41 | +3.41 | 0 из 20 | 0 из 20 |
| k3b_early5 | bass +5 ms | 4.08 ms / rot 15 / norm (-32.15) | 3.41 | S2 | 3.41 | +3.41 | 0 из 20 | 0 из 20 |
| k3b_early5 | bass +5 ms | 4.08 ms / rot 15 / norm (-32.15) | 3.41 | HYBRID | 3.41 | +3.41 | 0 из 20 | 0 из 20 |
| k3b_late5 | bass -5 ms | -4.90 ms / rot 0 / norm (-29.46) | 3.41 | BASELINE | 2.56 | +2.41 | 13 из 20 | 0 из 20 |
| k3b_late5 | bass -5 ms | -4.90 ms / rot 0 / norm (-29.46) | 3.41 | S2 | 3.41 | +3.41 | 8 из 20 | 0 из 20 |
| k3b_late5 | bass -5 ms | -4.90 ms / rot 0 / norm (-29.46) | 3.41 | HYBRID | 3.41 | +3.41 | 5 из 20 | 0 из 20 |
| s808_clean | owner's reference: no change | 0.00 ms / rot 0 / norm (-inf) | -inf | BASELINE | -inf | -inf | 0 из 19 | 19 из 19 |
| s808_clean | owner's reference: no change | 0.00 ms / rot 0 / norm (-inf) | -inf | S2 | -inf | -inf | 0 из 19 | 19 из 19 |
| s808_clean | owner's reference: no change | 0.00 ms / rot 0 / norm (-inf) | -inf | HYBRID | -inf | -inf | 0 из 19 | 19 из 19 |
| s808_bass_m11 | bass +11 ms (back to the reference) | 11.00 ms / rot 0 / norm (-33.97) | 5.70 | BASELINE | 5.70 | +5.70 | 1 из 19 | 0 из 19 |
| s808_bass_m11 | bass +11 ms (back to the reference) | 11.00 ms / rot 0 / norm (-33.97) | 5.70 | S2 | 5.70 | +5.70 | 0 из 19 | 0 из 19 |
| s808_bass_m11 | bass +11 ms (back to the reference) | 11.00 ms / rot 0 / norm (-33.97) | 5.70 | HYBRID | 5.70 | +5.70 | 0 из 19 | 0 из 19 |

## T5. Чувствительность S-2 к весам

Доля окон, где решение варианта совпадает с решением варианта по умолчанию (тот же кандидат), и решение по всему файлу.

| вариант | k3b_clean | k3b_inv | k3b_early5 | k3b_late5 | s808_clean | s808_bass_m11 | moon_kick_bass | bruhti_kick_bass |
|---|---|---|---|---|---|---|---|---|
| default | 1.00; 0.00 ms / rot 0 / norm | 1.00; -4.90 ms / rot 105 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm |
| attackx0 | 0.65; -2.45 ms / rot 45 / norm | 0.60; -4.90 ms / rot 105 / norm | 0.85; 0.00 ms / rot 0 / norm | 0.70; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 0.73; 0.00 ms / rot 0 / norm | 0.92; 0.00 ms / rot 0 / norm |
| attackx0.5 | 1.00; 0.00 ms / rot 0 / norm | 1.00; -4.90 ms / rot 105 / norm | 0.85; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm |
| attackx2 | 1.00; 0.00 ms / rot 0 / norm | 0.95; -4.90 ms / rot 105 / norm | 0.95; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 0.93; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm |
| centroidx0 | 0.60; -4.35 ms / rot 120 / inv | 0.40; -4.90 ms / rot 105 / norm | 0.70; 0.00 ms / rot 0 / norm | 0.35; -9.52 ms / rot 60 / inv | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 0.80; 0.00 ms / rot 120 / norm | 0.88; 0.00 ms / rot 0 / norm |
| centroidx0.5 | 0.90; 0.00 ms / rot 0 / norm | 0.70; -4.90 ms / rot 105 / norm | 0.70; 0.00 ms / rot 0 / norm | 0.90; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 0.73; 0.00 ms / rot 120 / norm | 0.96; 0.00 ms / rot 0 / norm |
| centroidx2 | 1.00; 0.00 ms / rot 0 / norm | 0.70; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 0.70; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 0.80; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm |
| clickx0 | 0.70; 0.00 ms / rot 0 / norm | 0.10; 0.00 ms / rot 0 / norm | 0.90; 0.00 ms / rot 0 / norm | 0.70; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 0.73; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm |
| clickx0.5 | 0.75; 0.00 ms / rot 0 / norm | 0.35; -4.90 ms / rot 105 / norm | 0.90; 0.00 ms / rot 0 / norm | 0.60; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 0.80; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm |
| clickx2 | 1.00; 0.00 ms / rot 0 / norm | 0.95; -4.90 ms / rot 105 / norm | 0.75; 0.00 ms / rot 0 / norm | 0.70; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 0.73; 0.00 ms / rot 120 / norm | 0.98; 0.00 ms / rot 0 / norm |
| gx0 | 0.70; 0.00 ms / rot 0 / norm | 0.55; -4.90 ms / rot 105 / norm | 0.95; 0.00 ms / rot 0 / norm | 0.70; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 0.87; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm |
| gx0.5 | 1.00; 0.00 ms / rot 0 / norm | 1.00; -4.90 ms / rot 105 / norm | 0.95; 0.00 ms / rot 0 / norm | 0.70; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 0.87; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm |
| gx2 | 1.00; 0.00 ms / rot 0 / norm | 0.70; -4.90 ms / rot 105 / norm | 1.00; 0.00 ms / rot 0 / norm | 0.80; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 0.80; 0.00 ms / rot 120 / norm | 1.00; 0.00 ms / rot 0 / norm |
| punchx0 | 1.00; 0.00 ms / rot 0 / norm | 0.75; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 0.95; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 0.80; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm |
| punchx0.5 | 1.00; 0.00 ms / rot 0 / norm | 0.80; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 0.80; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm |
| punchx2 | 0.75; 0.00 ms / rot 0 / norm | 0.80; -4.90 ms / rot 105 / norm | 0.65; 0.00 ms / rot 0 / norm | 0.65; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 0.80; 0.00 ms / rot 120 / norm | 0.98; 0.00 ms / rot 0 / norm |

## T6. Чувствительность HYBRID к порогам

Доля окон, где решение варианта совпадает с решением варианта по умолчанию (тот же кандидат), и решение по всему файлу.

| вариант | k3b_clean | k3b_inv | k3b_early5 | k3b_late5 | s808_clean | s808_bass_m11 | moon_kick_bass | bruhti_kick_bass |
|---|---|---|---|---|---|---|---|---|
| default | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; -1.75 ms / rot 30 / inv | 1.00; 0.00 ms / rot 0 / norm |
| loose_x2 | 0.45; 0.00 ms / rot 0 / norm | 0.35; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 0.50; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 0.89; 0.00 ms / rot 0 / norm | 0.87; 0.00 ms / rot 0 / norm | 0.96; 0.00 ms / rot 0 / norm |
| no_attack_posthoc | 0.85; 0.00 ms / rot 0 / norm | 0.40; -6.26 ms / rot 165 / norm | 1.00; 0.00 ms / rot 0 / norm | 0.70; -7.62 ms / rot 60 / inv | 0.89; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 0.91; 0.00 ms / rot 0 / norm |
| no_centroid | 0.45; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 0.55; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; -1.75 ms / rot 30 / inv | 1.00; 0.00 ms / rot 0 / norm |
| strict_x0.5 | 0.60; 0.00 ms / rot 0 / norm | 0.80; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 0.75; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm | 1.00; 0.00 ms / rot 0 / norm |

## T7. Совпадение трёх стратегий по окнам (варианты по умолчанию)

| материал | окон | все три одинаковы | из них все три — отказ | BASELINE = HYBRID | BASELINE = S-2 | S-2 = HYBRID |
|---|---|---|---|---|---|---|
| k3b_clean | 20 | 5 | 5 | 5 | 5 | 11 |
| k3b_inv | 20 | 2 | 2 | 5 | 2 | 2 |
| k3b_early5 | 20 | 18 | 18 | 20 | 18 | 18 |
| k3b_late5 | 20 | 1 | 1 | 1 | 1 | 12 |
| s808_clean | 19 | 19 | 19 | 19 | 19 | 19 |
| s808_bass_m11 | 19 | 18 | 18 | 18 | 18 | 19 |
| moon_kick_bass | 15 | 10 | 10 | 12 | 10 | 12 |
| bruhti_kick_bass | 85 | 56 | 56 | 56 | 56 | 85 |

## T8. По нотам: действие решения по всему файлу (медианы по ударам ноты)

| материал | стратегия | поправка | нота | ударов | НЧ, дБ | punch, дБ | click, дБ | атака, мс | центр, мс |
|---|---|---|---|---|---|---|---|---|---|
| k3b_clean | BASELINE | -1.90 ms / rot 0 / norm | A1 | 2 | -0.56 | -0.42 | +0.17 | -1.83 | -1.14 |
| k3b_clean | BASELINE | -1.90 ms / rot 0 / norm | B1 | 6 | +1.25 | +1.21 | -2.93 | +9.81 | -9.88 |
| k3b_clean | BASELINE | -1.90 ms / rot 0 / norm | D#1 | 1 | -0.19 | -0.29 | -0.06 | +0.70 | -0.44 |
| k3b_clean | BASELINE | -1.90 ms / rot 0 / norm | D1 | 1 | -0.15 | -0.32 | +0.01 | +0.16 | +0.34 |
| k3b_clean | BASELINE | -1.90 ms / rot 0 / norm | E1 | 2 | -0.21 | -0.30 | +0.15 | +22.56 | +0.07 |
| k3b_clean | BASELINE | -1.90 ms / rot 0 / norm | F#1 | 4 | +0.20 | +0.18 | +0.03 | -6.26 | +3.35 |
| k3b_clean | BASELINE | -1.90 ms / rot 0 / norm | G1 | 12 | +0.56 | -0.97 | +2.24 | -38.55 | +5.51 |
| k3b_clean | S2 | без поправки | все | 28 | 0 | 0 | 0 | 0 | 0 |
| k3b_clean | HYBRID | без поправки | все | 28 | 0 | 0 | 0 | 0 | 0 |
| k3b_inv | BASELINE | 0.00 ms / rot 75 / norm | A1 | 2 | +1.86 | -1.91 | -0.22 | -1.54 | -1.37 |
| k3b_inv | BASELINE | 0.00 ms / rot 75 / norm | B1 | 6 | +0.66 | +0.33 | +3.48 | -14.08 | +7.21 |
| k3b_inv | BASELINE | 0.00 ms / rot 75 / norm | D#1 | 1 | -0.38 | -0.49 | -0.87 | +18.50 | +0.93 |
| k3b_inv | BASELINE | 0.00 ms / rot 75 / norm | D1 | 1 | -0.32 | -0.86 | +0.00 | -0.45 | -5.51 |
| k3b_inv | BASELINE | 0.00 ms / rot 75 / norm | E1 | 2 | -0.22 | -0.46 | -0.80 | -9.64 | -1.48 |
| k3b_inv | BASELINE | 0.00 ms / rot 75 / norm | F#1 | 4 | -0.19 | +0.71 | -0.06 | +12.63 | -3.02 |
| k3b_inv | BASELINE | 0.00 ms / rot 75 / norm | G1 | 12 | +1.73 | -2.86 | -0.86 | -10.52 | +0.10 |
| k3b_inv | S2 | -4.90 ms / rot 105 / norm | A1 | 2 | -0.01 | +0.04 | -0.15 | +9.76 | -0.40 |
| k3b_inv | S2 | -4.90 ms / rot 105 / norm | B1 | 6 | +0.16 | +0.04 | +2.84 | -18.15 | -0.07 |
| k3b_inv | S2 | -4.90 ms / rot 105 / norm | D#1 | 1 | -0.06 | +0.12 | -2.35 | +35.96 | -1.11 |
| k3b_inv | S2 | -4.90 ms / rot 105 / norm | D1 | 1 | +0.08 | -0.74 | -0.07 | -0.07 | -0.34 |
| k3b_inv | S2 | -4.90 ms / rot 105 / norm | E1 | 2 | -0.03 | +0.13 | -1.76 | -0.75 | -1.61 |
| k3b_inv | S2 | -4.90 ms / rot 105 / norm | F#1 | 4 | +0.11 | +1.01 | +0.05 | +0.00 | -1.54 |
| k3b_inv | S2 | -4.90 ms / rot 105 / norm | G1 | 12 | +0.44 | -0.47 | +2.13 | -12.20 | +2.01 |
| k3b_inv | HYBRID | без поправки | все | 28 | 0 | 0 | 0 | 0 | 0 |
| k3b_early5 | BASELINE | без поправки | все | 28 | 0 | 0 | 0 | 0 | 0 |
| k3b_early5 | S2 | без поправки | все | 28 | 0 | 0 | 0 | 0 | 0 |
| k3b_early5 | HYBRID | без поправки | все | 28 | 0 | 0 | 0 | 0 | 0 |
| k3b_late5 | BASELINE | 0.82 ms / rot 165 / norm | A1 | 2 | -0.19 | -2.03 | -0.25 | -0.88 | -8.21 |
| k3b_late5 | BASELINE | 0.82 ms / rot 165 / norm | B1 | 6 | +1.27 | -1.06 | -0.35 | +2.36 | +6.13 |
| k3b_late5 | BASELINE | 0.82 ms / rot 165 / norm | D1 | 1 | -0.09 | +0.12 | -0.00 | +9.00 | -4.35 |
| k3b_late5 | BASELINE | 0.82 ms / rot 165 / norm | E1 | 3 | +0.32 | +2.48 | +0.01 | -1.00 | -10.15 |
| k3b_late5 | BASELINE | 0.82 ms / rot 165 / norm | F#1 | 4 | +0.67 | +0.26 | +0.05 | +11.72 | -4.60 |
| k3b_late5 | BASELINE | 0.82 ms / rot 165 / norm | G1 | 12 | +2.63 | -2.69 | +0.50 | -1.00 | +30.47 |
| k3b_late5 | S2 | без поправки | все | 28 | 0 | 0 | 0 | 0 | 0 |
| k3b_late5 | HYBRID | без поправки | все | 28 | 0 | 0 | 0 | 0 | 0 |
| s808_clean | BASELINE | без поправки | все | 35 | 0 | 0 | 0 | 0 | 0 |
| s808_clean | S2 | без поправки | все | 35 | 0 | 0 | 0 | 0 | 0 |
| s808_clean | HYBRID | без поправки | все | 35 | 0 | 0 | 0 | 0 | 0 |
| s808_bass_m11 | BASELINE | без поправки | все | 35 | 0 | 0 | 0 | 0 | 0 |
| s808_bass_m11 | S2 | без поправки | все | 35 | 0 | 0 | 0 | 0 | 0 |
| s808_bass_m11 | HYBRID | без поправки | все | 35 | 0 | 0 | 0 | 0 | 0 |
| moon_kick_bass | BASELINE | без поправки | все | 24 | 0 | 0 | 0 | 0 | 0 |
| moon_kick_bass | S2 | без поправки | все | 24 | 0 | 0 | 0 | 0 | 0 |
| moon_kick_bass | HYBRID | -1.75 ms / rot 30 / inv | A1 | 4 | +4.50 | +1.19 | +2.65 | -0.38 | +4.78 |
| moon_kick_bass | HYBRID | -1.75 ms / rot 30 / inv | A2 | 4 | -0.01 | -0.03 | -0.18 | +0.00 | +0.29 |
| moon_kick_bass | HYBRID | -1.75 ms / rot 30 / inv | D2 | 7 | +1.55 | +1.69 | -0.31 | +0.25 | -9.78 |
| moon_kick_bass | HYBRID | -1.75 ms / rot 30 / inv | G1 | 4 | -2.89 | -0.04 | -0.06 | +0.19 | -5.75 |
| moon_kick_bass | HYBRID | -1.75 ms / rot 30 / inv | G2 | 5 | +0.02 | +0.18 | -0.10 | +0.00 | +0.20 |
| bruhti_kick_bass | BASELINE | без поправки | все | 88 | 0 | 0 | 0 | 0 | 0 |
| bruhti_kick_bass | S2 | без поправки | все | 88 | 0 | 0 | 0 | 0 | 0 |
| bruhti_kick_bass | HYBRID | без поправки | все | 88 | 0 | 0 | 0 | 0 | 0 |

## T9. Признак «атака 10–90 %» без поправки: распределение по ударам

| материал | ударов | атака < 5 мс | 5–20 мс | > 20 мс | медиана, мс |
|---|---|---|---|---|---|
| k3b_clean | 28 | 5 | 10 | 13 | 11.2 |
| k3b_inv | 28 | 4 | 18 | 6 | 14.7 |
| k3b_early5 | 28 | 7 | 18 | 3 | 5.7 |
| k3b_late5 | 28 | 22 | 2 | 4 | 3.0 |
| s808_clean | 35 | 19 | 14 | 2 | 4.7 |
| s808_bass_m11 | 35 | 15 | 16 | 4 | 6.3 |
| moon_kick_bass | 24 | 23 | 1 | 0 | 0.6 |
| bruhti_kick_bass | 88 | 3 | 39 | 46 | 20.8 |

## T10. Рендеры для прослушивания (плагин, решения по всему файлу)

| материал | стратегия | поправка | статус | DELAY, мс | инверсия | ROTATE, ° | частота, Гц | рендер плагина против модели стенда, дБ |
|---|---|---|---|---|---|---|---|---|
| k3b_clean | BASELINE | -1.90 ms / rot 0 / norm | Result | -1.900 | 0 | 0 | 49.50 | -55.5 |
| k3b_clean | S2 | 0.00 ms / rot 0 / norm | NoStableSolution | 0.000 | 0 | 0 | 49.50 | -inf |
| k3b_clean | HYBRID | 0.00 ms / rot 0 / norm | AlreadyAligned | 0.000 | 0 | 0 | 49.50 | -inf |
| k3b_inv | BASELINE | 0.00 ms / rot 75 / norm | Result | 0.000 | 0 | 75 | 49.50 | -177.1 |
| k3b_inv | S2 | -4.90 ms / rot 105 / norm | Result | -4.900 | 0 | 105 | 49.50 | -62.8 |
| k3b_inv | HYBRID | 0.00 ms / rot 0 / norm | AlreadyAligned | 0.000 | 0 | 0 | 49.50 | -inf |
| k3b_early5 | BASELINE | 0.00 ms / rot 0 / norm | AlreadyAligned | 0.000 | 0 | 0 | 49.00 | -inf |
| k3b_early5 | S2 | 0.00 ms / rot 0 / norm | NoStableSolution | 0.000 | 0 | 0 | 49.00 | -inf |
| k3b_early5 | HYBRID | 0.00 ms / rot 0 / norm | AlreadyAligned | 0.000 | 0 | 0 | 49.00 | -inf |
| k3b_late5 | BASELINE | 0.82 ms / rot 165 / norm | Result | 0.820 | 0 | 165 | 50.00 | -57.7 |
| k3b_late5 | S2 | 0.00 ms / rot 0 / norm | NoStableSolution | 0.000 | 0 | 0 | 50.00 | -inf |
| k3b_late5 | HYBRID | 0.00 ms / rot 0 / norm | AlreadyAligned | 0.000 | 0 | 0 | 50.00 | -inf |
| s808_clean | BASELINE | 0.00 ms / rot 0 / norm | NoSafeImprovement | 0.000 | 0 | 0 | 42.00 | -inf |
| s808_clean | S2 | 0.00 ms / rot 0 / norm | AlreadyAligned | 0.000 | 0 | 0 | 42.00 | -inf |
| s808_clean | HYBRID | 0.00 ms / rot 0 / norm | AlreadyAligned | 0.000 | 0 | 0 | 42.00 | -inf |
| s808_bass_m11 | BASELINE | 0.00 ms / rot 0 / norm | AlreadyAligned | 0.000 | 0 | 0 | 41.50 | -inf |
| s808_bass_m11 | S2 | 0.00 ms / rot 0 / norm | NoSafeImprovement | 0.000 | 0 | 0 | 41.50 | -inf |
| s808_bass_m11 | HYBRID | 0.00 ms / rot 0 / norm | AlreadyAligned | 0.000 | 0 | 0 | 41.50 | -inf |
| moon_kick_bass | BASELINE | 0.00 ms / rot 0 / norm | NoSafeImprovement | 0.000 | 0 | 0 | 75.00 | -323.2 |
| moon_kick_bass | S2 | 0.00 ms / rot 0 / norm | NoStableSolution | 0.000 | 0 | 0 | 75.00 | -323.2 |
| moon_kick_bass | HYBRID | -1.75 ms / rot 30 / inv | Result | -1.750 | 1 | 30 | 75.00 | -116.0 |
| bruhti_kick_bass | BASELINE | 0.00 ms / rot 0 / norm | NoSafeImprovement | 0.000 | 0 | 0 | 82.00 | -inf |
| bruhti_kick_bass | S2 | 0.00 ms / rot 0 / norm | AlreadyAligned | 0.000 | 0 | 0 | 82.00 | -inf |
| bruhti_kick_bass | HYBRID | 0.00 ms / rot 0 / norm | AlreadyAligned | 0.000 | 0 | 0 | 82.00 | -inf |
