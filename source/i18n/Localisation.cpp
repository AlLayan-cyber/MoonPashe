#include "Localisation.h"
#include <iterator>

namespace moonphase::i18n
{
    namespace
    {
        struct Entry { const char* en; const char* ru; };

        // Order must match enum class Str.
        constexpr Entry table[] =
        {
            { "INTELLIGENT PHASE CORRECTION", "INTELLIGENT PHASE CORRECTION" },
            { "01. TRACK ALIGN", "01. TRACK ALIGN" },
            { "Kick ↔ Bass · Phase & Delay Sync", "Kick ↔ Bass · фаза и задержка" },
            { "02. STEREO CORRECT", "02. STEREO CORRECT" },
            { "6-Band Phase & Stereo Optimization", "Фаза и стерео в 6 полосах" },
            { "ON", "ON" },
            { "OFF", "OFF" },
            { "BYPASS", "BYPASS" },
            { "ORIGINAL", "ORIGINAL" },
            { "CORRECTED", "CORRECTED" },
            { "Main input", "Основной вход" },
            { "Sidechain", "Sidechain" },
            { "Stereo input", "Стереовход" },
            { "Latency compensation", "Компенсация задержки" },
            { "TRACK ALIGN corrects the main track (DELAY, PHASE INVERT, ROTATE). STEREO CORRECT analyses only so far: the audio is not changed yet.",
              "TRACK ALIGN корректирует основную дорожку (DELAY, PHASE INVERT, ROTATE). STEREO CORRECT пока только анализирует, звук не меняет." },

            // ---- hints
            { "Turns the Kick <-> Bass alignment block on or off. A switched-off block uses no CPU. While on, the plugin reports a small latency to the DAW so the track can be moved both earlier and later.",
              "Включает блок выравнивания Kick ↔ Bass. Выключенный блок не тратит CPU. Когда блок включён, плагин сообщает DAW небольшую задержку, чтобы трек можно было сдвигать и раньше, и позже." },
            { "Turns the 6-band stereo analysis and correction block on or off. A switched-off block uses no CPU.",
              "Включает блок анализа и коррекции стерео в 6 полосах. Выключенный блок не тратит CPU." },
            { "Bypasses all processing. The latency compensation is kept, so the track does not jump in time.",
              "Полностью обходит обработку. Компенсация задержки сохраняется, поэтому трек не сдвигается во времени." },
            { "Listen to the original (uncorrected) signal for comparison. It is time-aligned with the corrected signal, so you only hear the correction itself.",
              "Слушать оригинал без коррекции для сравнения. Он выровнен по времени с обработанным, поэтому слышна только сама коррекция." },
            { "Interface language: Russian / English.",
              "Язык интерфейса: русский / английский." },
            { "State of the main input: the track being corrected, for example Bass.",
              "Состояние основного входа: корректируемая дорожка, например Bass." },
            { "State of the Sidechain input: the reference track, for example Kick. In the DAW, route it to this plugin's Sidechain input.",
              "Состояние входа Sidechain: опорная дорожка, например Kick. В DAW направьте её на вход Sidechain этого плагина." },
            { "State of the stereo input analysed by STEREO CORRECT.",
              "Состояние стереовхода, который анализирует STEREO CORRECT." },
            { "Latency the plugin reports to the DAW while TRACK ALIGN is on. The DAW compensates it automatically; it lets the track be moved earlier as well as later.",
              "Задержка, которую плагин сообщает DAW, когда включён TRACK ALIGN. DAW компенсирует её автоматически; благодаря ей трек можно сдвигать и раньше, и позже." },

            // ---- stage 2-3: analysis and A/B
            { "ANALYZE", "ANALYZE" },
            { "Starts a 5-second analysis of Main and Sidechain. Play the part of the song where Kick and Bass play together. The clock only runs while audio is playing.",
              "Запускает 5-секундный анализ основного входа и Sidechain. Включите фрагмент, где Kick и Bass играют вместе. Счётчик идёт только пока звучит звук." },
            { "A / B", "A / B" },
            { "Switches between two complete settings A and B for comparison. The current settings are kept in the active slot.",
              "Переключает между двумя наборами настроек A и B для сравнения. Текущие настройки сохраняются в активном слоте." },
            { "Analysis", "Анализ" },
            { "Recommended shift", "Рекомендуемый сдвиг" },
            { "How far to move the main track (Bass) relative to the Sidechain (Kick). Minus = earlier, plus = later.",
              "На сколько сдвинуть основную дорожку (Bass) относительно Sidechain (Kick). Минус — раньше, плюс — позже." },
            { "earlier", "раньше" },
            { "later", "позже" },
            { "Polarity", "Полярность" },
            { "Whether the main track should be polarity-inverted. Inversion is only recommended if it clearly helps.",
              "Нужно ли инвертировать полярность основной дорожки. Инверсия предлагается, только если она явно помогает." },
            { "normal", "нормальная" },
            { "invert", "инвертировать" },
            { "Kick+Bass low end", "Низы Kick+Bass" },
            { "Change of the low-frequency energy (30-250 Hz) of Kick + Bass at the kick hits, compared with the current alignment. Plus = fuller, less cancellation.",
              "Изменение энергии низов (30–250 Гц) суммы Kick + Bass в моменты ударов по сравнению с текущим выравниванием. Плюс — плотнее, меньше взаимного гашения." },
            { "Stability", "Стабильность" },
            { "Share of kick hits that sound better with the recommended shift, and the spread of the best shift from hit to hit. A large spread means the bass changes a lot between notes.",
              "Доля ударов Kick, которые звучат лучше с рекомендованным сдвигом, и разброс лучшего сдвига от удара к удару. Большой разброс — бас сильно меняется от ноты к ноте." },
            { "hits", "ударов" },
            { "spread", "разброс" },
            { "Signal type", "Тип сигналов" },
            { "Same source: both inputs carry the same sound (e.g. two mics or DI + amp); the delay is measured with GCC-PHAT. Different instruments: the shift is chosen for the fullest low end.",
              "Один источник: на входах один и тот же звук (например, два микрофона или DI + усилитель); задержка измерена методом GCC-PHAT. Разные инструменты: сдвиг выбран для самых плотных низов." },
            { "same source", "один источник" },
            { "different instruments", "разные инструменты" },
            { "TRACK ALIGN - Kick/Bass low-end correlation vs shift", "TRACK ALIGN — корреляция низов Kick/Bass в зависимости от сдвига" },
            { "No analysis yet - press ANALYZE", "Анализа ещё не было — нажмите ANALYZE" },
            { "Measured correlation of the low end of Kick and Bass for every possible shift. Peaks up = shifts where they reinforce each other; the marker is the recommendation.",
              "Измеренная корреляция низов Kick и Bass для каждого возможного сдвига. Пики вверх — сдвиги, где они усиливают друг друга; маркер — рекомендация." },

            // ---- stage 4: correction
            { "DELAY", "DELAY" },
            { "Moves the main track (Bass) in time relative to the Sidechain (Kick), with sub-sample precision. Minus = earlier, plus = later. Double-click: 0.",
              "Сдвигает основную дорожку (Bass) во времени относительно Sidechain (Kick) с точностью до долей сэмпла. Минус — раньше, плюс — позже. Двойной щелчок — 0." },
            { "PHASE INVERT", "PHASE INVERT" },
            { "Inverts the polarity of the main track. The Sidechain is never changed.",
              "Инвертирует полярность основной дорожки. Sidechain никогда не меняется." },
            { "APPLY", "APPLY" },
            { "Sets DELAY and PHASE INVERT to the analysis recommendation. Only available for a RESULT.",
              "Устанавливает DELAY и PHASE INVERT по рекомендации анализа. Доступно только при статусе РЕЗУЛЬТАТ." },
            { "Current setting", "Текущая настройка" },
            { "Expected change of the Kick+Bass low end with the current DELAY / PHASE INVERT, calculated from the last analysis. Run ANALYZE again after big changes in the song.",
              "Ожидаемое изменение низов Kick+Bass при текущих DELAY / PHASE INVERT, рассчитанное по последнему анализу. После больших изменений в песне запустите ANALYZE снова." },
            { "ROTATE", "ROTATE" },
            { "Low-frequency phase rotation of the main track: an all-pass filter that turns the phase by this angle at the shown frequency (the main common Kick/Bass frequency found by ANALYZE). It changes the phase without moving the attack in time. 0 = off.",
              "Поворот фазы основной дорожки на низах: all-pass фильтр поворачивает фазу на этот угол на показанной частоте (главная общая частота Kick/Bass, найденная ANALYZE). Меняет фазу, не сдвигая атаку во времени. 0 — выключено." },
            { "rotation", "поворот" },

            // ---- stage 5: stereo analysis
            { "Starts a 5-second analysis of the stereo track in six bands. The clock only runs while audio is playing.",
              "Запускает 5-секундный анализ стереодорожки в шести полосах. Счётчик идёт только пока звучит звук." },
            { "Correlation", "Корреляция" },
            { "Live phase correlation of L and R: +1 = mono, 0 = unrelated (wide), -1 = opposite phase. Negative values are not always a fault: wide material can be intentional.",
              "Текущая фазовая корреляция L и R: +1 — моно, 0 — независимые (широко), −1 — противофаза. Отрицательные значения не всегда ошибка: широкий звук может быть намеренным." },
            { "Mono compatibility", "Моносовместимость" },
            { "Share of the energy that survives a mono fold-down (mid / (mid + side)). 100 % = mono, 50 % = fully wide, 0 % = cancels in mono.",
              "Доля энергии, которая остаётся при сложении в моно (mid / (mid + side)). 100 % — моно, 50 % — полностью широко, 0 % — гасится в моно." },
            { "Width", "Ширина" },
            { "Stereo width measured live: 0 % = mono, 100 % = unrelated L/R, 200 % = opposite phase.",
              "Измеренная ширина стерео: 0 % — моно, 100 % — независимые L/R, 200 % — противофаза." },
            { "M/S balance", "Баланс M/S" },
            { "Level of the mid (sum) relative to the side (difference) signal.",
              "Уровень mid (суммы) относительно side (разности)." },
            { "L/R delay", "Задержка L/R" },
            { "One channel is a delayed copy of the other. In mono this creates comb filtering (hollow sound). Measured with GCC-PHAT between L and R.",
              "Один канал — задержанная копия другого. В моно это даёт гребёнку (полый звук). Измерено методом GCC-PHAT между L и R." },
            { "R later", "R позже" },
            { "L later", "L позже" },
            { "mono", "моно" },
            { "corr", "корр" },
            { "Result of the analysis in this band. Hover the value for details.",
              "Результат анализа в этой полосе. Наведите на значение, чтобы увидеть подробности." },

            // ---- stage 6-8: stereo correction UI
            { "AMOUNT", "AMOUNT" },
            { "How much of the automatic stereo correction you hear: 0 % = original, 100 % = the optimizer's full decision. Turn it down if it is too much.",
              "Сколько автоматической коррекции стерео слышно: 0 % — оригинал, 100 % — полное решение оптимизатора. Убавьте, если слишком." },
            { "STEREO WIDTH", "STEREO WIDTH" },
            { "Width of the selected band: level of its side (difference) signal. 100 % = unchanged, 0 % = mono.",
              "Ширина выбранной полосы: уровень её side-сигнала (разности). 100 % — без изменений, 0 % — моно." },
            { "MID/SIDE BALANCE", "MID/SIDE BALANCE" },
            { "Balance between mid and side in the selected band. + = more centre, - = more sides. Total level stays about the same.",
              "Баланс mid и side в выбранной полосе. + — больше центра, − — больше сторон. Общий уровень почти не меняется." },
            { "PHASE ROTATION", "PHASE ROTATION" },
            { "Turns the phase of R against L in the selected band (L by -half, R by +half, the centre stays). Amplitude does not change.",
              "Поворачивает фазу R относительно L в выбранной полосе (L на −половину, R на +половину, центр на месте). Амплитуда не меняется." },
            { "Band", "Полоса" },
            { "AUTO", "AUTO" },
            { "MANUAL", "MANUAL" },
            { "\xe2\x86\xba AUTO", "\xe2\x86\xba AUTO" },
            { "Give this band back to the optimizer: its values return to the automatic decision.",
              "Вернуть полосу оптимизатору: значения возвращаются к автоматическому решению." },
            { "RESET ALL TO AUTO", "ВСЁ В AUTO" },
            { "All bands and the L/R delay return to the optimizer's decision; manual changes are undone.",
              "Все полосы и задержка L/R возвращаются к решению оптимизатора; ручные изменения отменяются." },
            { "The plugin changed nothing. Select a band to adjust it by hand.",
              "Плагин ничего не менял. Выберите полосу, чтобы настроить вручную." },
            { "no signal", "нет сигнала" },
            { "not touched", "не трогали" },
            { "wide, kept", "широко, оставлено" },
            { "in parts, not touched", "местами, не трогали" },
            { "fixed by L/R delay", "исправлено задержкой L/R" },
            { "phase", "фаза" },
            { "width", "ширина" },
            { "no safe fix", "нет безопасного исправления" },
            { "L/R", "L/R" },
            { "L/R DELAY", "L/R DELAY" },
            { "Delays the earlier channel so that L and R line up again (removes comb filtering in mono). + = R was late, L is delayed.",
              "Задерживает опередивший канал, чтобы L и R снова совпали (убирает гребёнку в моно). + — R опаздывал, задерживается L." },
            { "found", "найдено" },
            { "Window size", "Размер окна" },
            { "Scale of the plugin window. The size is saved in the project and as the default for new windows.",
              "Масштаб окна плагина. Размер сохраняется в проекте и как размер по умолчанию для новых окон." },
            { "Maximum correction with minimal change", "Максимум коррекции при минимуме изменений" },
            { "CPU", "CPU" },
            { "Share of the audio time the plugin uses for processing (measured in this instance).",
              "Доля времени звукового потока, которую плагин тратит на обработку (измерено в этом экземпляре)." },
            { "ANALYSIS RESULTS", "РЕЗУЛЬТАТЫ" },
            { "Six bands. The curve shows how much energy survives in mono (higher is better). Click a band to see and adjust what was done in it.",
              "Шесть полос. Кривая показывает, сколько энергии остаётся в моно (выше — лучше). Щёлкните полосу, чтобы увидеть и поправить, что в ней сделано." },
            { "Press ANALYZE: the plugin listens to 5 s and corrects only what is a real phase problem.",
              "Нажмите ANALYZE: плагин послушает 5 с и исправит только настоящие фазовые проблемы." },
            { "GONIOMETER", "ГОНИОМЕТР" },
            { "Output L/R as a picture: vertical line = mono, wide cloud = wide stereo, horizontal = opposite phase (cancels in mono).",
              "Выход L/R в виде картинки: вертикальная линия — моно, широкое облако — широкое стерео, горизонталь — противофаза (гасится в моно)." },
            { "Output levels: left, mid (mono sum), right.", "Уровни выхода: левый, mid (моно-сумма), правый." },
            { "v1.0", "v1.0" },
            { "phase aligned (smooth)", "фаза выровнена плавно" },
            { "AI: wide on purpose", "AI: широко намеренно" },
            { "AI advisor", "AI-советник" },
            { "FOLLOW", "FOLLOW" },
            { "Per-hit phase: for every kick hit the plugin chooses the rotation of the main track (within +-45 deg of ROTATE) that makes Kick + Bass strongest in the low end, and glides to it 25 ms before the hit. Needs the sidechain.",
              "Фаза на каждом ударе: для каждого удара kick плагин выбирает поворот фазы основной дорожки (в пределах +-45 град. от ROTATE), при котором низы Kick + Bass сильнее всего, и плавно переходит к нему за 25 мс до удара. Нужен Sidechain." },
            { "last hit", "последний удар" },
            { "MONO", "MONO" },
            { "Listen in mono (L + R) / 2 to check what the correction does for mono playback. Monitoring only: not saved in A/B.",
              "Слушать в моно (L + R) / 2, чтобы проверить, что коррекция даёт при моно-воспроизведении. Только прослушивание: в A/B не входит." },
            { "\xce\x94", "\xce\x94" },
            { "Listen to the difference: only what the plugin changed (corrected minus original). Silence means nothing was changed.",
              "Слушать разницу: только то, что изменил плагин (исправленное минус оригинал). Тишина — ничего не изменено." },
            { "Checked on the audio", "Проверено на звуке" },
            { "Measured by the optimizer on the analysed audio, at AMOUNT 100 %: mono compatibility before and after, and the largest change of the timbre of L or R (third octaves).",
              "Измерено оптимизатором на проанализированном звуке при AMOUNT 100 %: моносовместимость до и после и наибольшее изменение тембра L или R (по третям октавы)." },
            { "timbre", "тембр" },
            { "at AMOUNT 100 %", "при AMOUNT 100 %" },
        };

        static_assert (std::size (table) == (size_t) Str::Count, "Localisation table does not match Str enum");

        struct StatusEntry { const char* en; const char* ru; const char* hintEn; const char* hintRu; };

        // Order must match enum class SignalStatus.
        constexpr StatusEntry statusTable[] =
        {
            { "BLOCK OFF", "БЛОК ВЫКЛЮЧЕН",
              "The block is off and does no analysis.", "Блок выключен и ничего не анализирует." },
            { "WAITING FOR AUDIO", "ЖДУ ЗВУК",
              "No audio is arriving: the input is silent or playback is stopped. Start playback.",
              "Звук не поступает: вход тихий или воспроизведение остановлено. Запустите воспроизведение." },
            { "SIGNAL TOO LOW", "СИГНАЛ СЛИШКОМ ТИХИЙ",
              "The level is too low for reliable analysis. Check the track gain or choose a louder section.",
              "Уровень слишком низкий для надёжного анализа. Проверьте уровень дорожки или выберите более громкий фрагмент." },
            { "SIDECHAIN NOT CONNECTED", "SIDECHAIN НЕ ПОДКЛЮЧЁН",
              "In the DAW, route the reference track (for example Kick) to this plugin's Sidechain input.",
              "В DAW направьте опорную дорожку (например Kick) на вход Sidechain этого плагина." },
            { "SIDECHAIN SILENT", "SIDECHAIN БЕЗ ЗВУКА",
              "The Sidechain is connected but silent. Check that the reference track plays and is sent to the Sidechain.",
              "Sidechain подключён, но звука нет. Проверьте, что опорная дорожка играет и отправлена на Sidechain." },
            { "NEEDS STEREO", "НУЖЕН СТЕРЕОСИГНАЛ",
              "STEREO CORRECT works on stereo tracks. Insert the plugin on a stereo track.",
              "STEREO CORRECT работает со стереодорожками. Поставьте плагин на стереодорожку." },
            { "SIGNAL OK", "СИГНАЛ ЕСТЬ",
              "Audio is arriving at a level suitable for analysis.",
              "Звук поступает с уровнем, подходящим для анализа." },
        };

        static_assert (std::size (statusTable) == (size_t) SignalStatus::SignalOk + 1, "Status table does not match SignalStatus enum");

        // Order must match enum class AnalysisStatus.
        constexpr StatusEntry analysisTable[] =
        {
            { "BLOCK OFF", "БЛОК ВЫКЛЮЧЕН",
              "TRACK ALIGN is off.", "TRACK ALIGN выключен." },
            { "PRESS ANALYZE", "НАЖМИТЕ ANALYZE",
              "Play the part where Kick and Bass play together and press ANALYZE.",
              "Включите фрагмент, где Kick и Bass играют вместе, и нажмите ANALYZE." },
            { "WAITING FOR AUDIO", "ЖДУ ЗВУК",
              "The analysis is paused until audio arrives. Start playback.",
              "Анализ на паузе, пока не поступит звук. Запустите воспроизведение." },
            { "ANALYZING", "АНАЛИЗ",
              "Collecting audio. Keep playback running.",
              "Идёт сбор звука. Не останавливайте воспроизведение." },
            { "CALCULATING", "РАСЧЁТ",
              "The collected audio is being analysed.", "Собранный звук анализируется." },
            { "RESULT", "РЕЗУЛЬТАТ",
              "A shift that improves the low end without risk was found.",
              "Найден сдвиг, который улучшает низы без риска." },
            { "ALREADY ALIGNED", "УЖЕ ВЫРОВНЕНО",
              "The current alignment is already the best one. No change is needed.",
              "Текущее выравнивание уже лучшее. Менять ничего не нужно." },
            { "NO STABLE SOLUTION", "НЕТ УСТОЙЧИВОГО РЕШЕНИЯ",
              "The best shift differs too much from hit to hit (the bass changes between notes). A fixed shift would not help reliably.",
              "Лучший сдвиг слишком отличается от удара к удару (бас меняется от ноты к ноте). Постоянный сдвиг не поможет надёжно." },
            { "NO SAFE IMPROVEMENT", "НЕТ БЕЗОПАСНОГО УЛУЧШЕНИЯ",
              "No shift improves the low end enough to be worth changing the sound.",
              "Ни один сдвиг не улучшает низы настолько, чтобы стоило менять звук." },
            { "NO KICK HITS FOUND", "УДАРЫ KICK НЕ НАЙДЕНЫ",
              "No clear kick hits were found in the Sidechain. Check that the Kick is routed to the Sidechain and analyse a part with kick hits.",
              "В Sidechain не найдено чётких ударов. Проверьте, что Kick направлен на Sidechain, и анализируйте фрагмент с ударами." },
            { "SIDECHAIN NOT CONNECTED", "SIDECHAIN НЕ ПОДКЛЮЧЁН",
              "In the DAW, route the reference track (for example Kick) to this plugin's Sidechain input.",
              "В DAW направьте опорную дорожку (например Kick) на вход Sidechain этого плагина." },
            { "SIDECHAIN SILENT", "SIDECHAIN БЕЗ ЗВУКА",
              "The Sidechain was silent during the analysis.", "Во время анализа на Sidechain не было звука." },
            { "MAIN SIGNAL TOO LOW", "ОСНОВНОЙ СИГНАЛ СЛИШКОМ ТИХИЙ",
              "The main track (Bass) was too quiet during the analysis.", "Основная дорожка (Bass) была слишком тихой во время анализа." },
        };

        static_assert (std::size (analysisTable) == (size_t) AnalysisStatus::MainTooLow + 1, "Analysis table does not match AnalysisStatus enum");

        juce::String pick (const char* en, const char* ru, Lang lang)
        {
            return juce::String::fromUTF8 (lang == Lang::Ru ? ru : en);
        }
    }

    juce::String get (Str id, Lang lang)
    {
        const auto& e = table[(size_t) id];
        return pick (e.en, e.ru, lang);
    }

    juce::String statusText (SignalStatus status, Lang lang)
    {
        const auto& e = statusTable[(size_t) status];
        return pick (e.en, e.ru, lang);
    }

    juce::String statusHint (SignalStatus status, Lang lang)
    {
        const auto& e = statusTable[(size_t) status];
        return pick (e.hintEn, e.hintRu, lang);
    }

    namespace
    {
        constexpr StatusEntry stereoStatusTable[] =
        {
            { "BLOCK OFF", "БЛОК ВЫКЛЮЧЕН", "STEREO CORRECT is off.", "STEREO CORRECT выключен." },
            { "PRESS ANALYZE", "НАЖМИТЕ ANALYZE", "Play a typical part of the track and press ANALYZE.",
              "Включите типичный фрагмент трека и нажмите ANALYZE." },
            { "WAITING FOR AUDIO", "ЖДУ ЗВУК", "The analysis is paused until audio arrives. Start playback.",
              "Анализ на паузе, пока не поступит звук. Запустите воспроизведение." },
            { "ANALYZING", "АНАЛИЗ", "Collecting audio. Keep playback running.", "Идёт сбор звука. Не останавливайте воспроизведение." },
            { "CALCULATING", "РАСЧЁТ", "The collected audio is being analysed.", "Собранный звук анализируется." },
            { "PROBLEMS FOUND", "НАЙДЕНЫ ПРОБЛЕМЫ", "Some bands lose energy in mono because of their phase. See the bands below.",
              "В некоторых полосах из-за фазы теряется энергия в моно. Смотрите полосы ниже." },
            { "NO PHASE PROBLEMS", "ФАЗОВЫХ ПРОБЛЕМ НЕТ", "No band has a phase problem. Wide bands are intentional and are left as they are.",
              "Ни в одной полосе нет фазовой проблемы. Широкие полосы считаются намеренными и не трогаются." },
            { "NEEDS STEREO", "НУЖЕН СТЕРЕОСИГНАЛ", "STEREO CORRECT works on stereo tracks.", "STEREO CORRECT работает со стереодорожками." },
            { "SIGNAL TOO LOW", "СИГНАЛ СЛИШКОМ ТИХИЙ", "The track was too quiet during the analysis.", "Дорожка была слишком тихой во время анализа." },
            { "CORRECTED", "ИСПРАВЛЕНО",
              "The phase problems were corrected. Every correction was checked on the analysed audio: more energy in mono, timbre and L/R balance unchanged. AMOUNT sets how much of it you hear.",
              "Фазовые проблемы исправлены. Каждое исправление проверено на проанализированном звуке: в моно энергии больше, тембр и баланс L/R не изменились. AMOUNT задаёт, сколько исправления слышно." },
            { "NO SAFE IMPROVEMENT", "НЕТ БЕЗОПАСНОГО УЛУЧШЕНИЯ",
              "Problems were found, but no correction improved mono without changing the sound. Nothing was changed; you can adjust a band by hand.",
              "Проблемы найдены, но ни одно исправление не улучшило моно, не меняя звук. Ничего не изменено; полосу можно поправить вручную." },
        };
        static_assert (std::size (stereoStatusTable) == (size_t) StereoAnalysisStatus::NoSafeImprovement + 1, "stereo status table");

        constexpr StatusEntry bandClassTable[] =
        {
            { "no signal", "нет сигнала", "There is no energy in this band.", "В этой полосе нет энергии." },
            { "OK", "норма", "L and R are in phase: fine in mono.", "L и R в фазе: в моно всё хорошо." },
            { "wide (intentional)", "широко (намеренно)",
              "L and R carry different material (reverb, doubles, panning). This is a stereo effect, not a fault: it is left as it is.",
              "В L и R разный материал (реверб, дубли, панорама). Это стереоэффект, а не ошибка: он остаётся как есть." },
            { "problem in parts", "проблема местами",
              "A phase problem occurs only in some parts of the analysed audio (see the times in the details).",
              "Фазовая проблема есть только в отдельных местах анализируемого фрагмента (время — в подробностях)." },
            { "phase problem", "фазовая проблема",
              "L and R carry the same sound with a large phase difference: it loses energy in mono.",
              "В L и R один и тот же звук с большой разницей фаз: в моно он теряет энергию." },
            { "polarity", "полярность",
              "L and R are nearly opposite: one side is probably inverted. Large loss in mono.",
              "L и R почти в противофазе: вероятно, одна сторона инвертирована. Большая потеря в моно." },
            { "L/R delay", "задержка L/R",
              "One channel is a delayed copy of the other: comb filtering in mono.",
              "Один канал — задержанная копия другого: гребёнка в моно." },
        };
        static_assert (std::size (bandClassTable) == 7, "band class table");
    }

    juce::String stereoStatusText (StereoAnalysisStatus status, Lang lang)
    {
        const auto& e = stereoStatusTable[(size_t) status];
        return pick (e.en, e.ru, lang);
    }

    juce::String stereoStatusHint (StereoAnalysisStatus status, Lang lang)
    {
        const auto& e = stereoStatusTable[(size_t) status];
        return pick (e.hintEn, e.hintRu, lang);
    }

    juce::String bandClassText (int bandClass, Lang lang)
    {
        const auto& e = bandClassTable[(size_t) juce::jlimit (0, 6, bandClass)];
        return pick (e.en, e.ru, lang);
    }

    juce::String bandClassHint (int bandClass, Lang lang)
    {
        const auto& e = bandClassTable[(size_t) juce::jlimit (0, 6, bandClass)];
        return pick (e.hintEn, e.hintRu, lang);
    }

    juce::String analysisText (AnalysisStatus status, Lang lang)
    {
        const auto& e = analysisTable[(size_t) status];
        return pick (e.en, e.ru, lang);
    }

    juce::String analysisHint (AnalysisStatus status, Lang lang)
    {
        const auto& e = analysisTable[(size_t) status];
        return pick (e.hintEn, e.hintRu, lang);
    }

    Lang systemDefault()
    {
        return juce::SystemStats::getUserLanguage().startsWithIgnoreCase ("ru") ? Lang::Ru : Lang::En;
    }
}
