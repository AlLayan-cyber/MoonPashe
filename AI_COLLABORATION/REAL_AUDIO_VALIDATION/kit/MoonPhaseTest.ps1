# MOON PHASE - Windows-комплект для проверки на реальном аудио (протокол v1.3.2)
# Запуск: двойной щелчок по MoonPhaseTest.cmd (или: powershell -ExecutionPolicy Bypass -File MoonPhaseTest.ps1)
# Без параметров показывает меню. Можно и сразу: -Action check|newcase|ta|follow|measure|ab|reveal|install|open
# Необязательные параметры (тогда вопросов нет): -Case <имя> -Kick/-Bass/-Before/-After <файл> -Label <метка> -Run <папка прогона> -Mode 1|2|3 -File1/-File2 <файл> -Set <папка A/B>
param([string]$Action = '', [string]$Case = '', [string]$Kick = '', [string]$Bass = '', [string]$Before = '', [string]$After = '',
      [string]$Label = '', [string]$Run = '', [string]$Mode = '', [string]$File1 = '', [string]$File2 = '', [string]$Set = '', [string]$Name = '')

$ErrorActionPreference = 'Stop'
$Kit   = $PSScriptRoot
$Root  = Split-Path -Parent $Kit                       # ...\REAL_AUDIO_VALIDATION
$Exe   = Join-Path $Kit 'bin\MoonPhaseValidate.exe'
$Vst3  = Join-Path $Kit 'bin\plugin\MOON PHASE.vst3'
$Alone = Join-Path $Kit 'bin\plugin\MOON PHASE.exe'
$Py    = 'python'
Add-Type -AssemblyName System.Windows.Forms

function Say($t, $c = 'Gray') { Write-Host $t -ForegroundColor $c }
function Stamp { (Get-Date).ToString('yyyy-MM-dd_HHmm') }
function ExeTag { (Get-FileHash $Exe -Algorithm SHA256).Hash.Substring(0, 8).ToLower() }

function PickFile($title) {
    $d = New-Object System.Windows.Forms.OpenFileDialog
    $d.Title = $title; $d.Filter = 'WAV (*.wav)|*.wav'; $d.Multiselect = $false
    if ($d.ShowDialog() -ne 'OK') { throw "Отменено: $title" }
    return $d.FileName
}

function PickFromList($items, $prompt) {
    if ($items.Count -eq 0) { throw 'Список пуст' }
    for ($i = 0; $i -lt $items.Count; $i++) { Say ("  {0,2}) {1}" -f ($i + 1), $items[$i]) }
    $n = Read-Host $prompt
    if (-not ($n -match '^\d+$') -or [int]$n -lt 1 -or [int]$n -gt $items.Count) { throw 'Неверный номер' }
    return $items[[int]$n - 1]
}

function Cases { @(Get-ChildItem (Join-Path $Root 'input') -Directory | Where-Object { Test-Path (Join-Path $_.FullName 'case.txt') } | ForEach-Object { $_.Name }) }

function NewOut($sub, $name) {
    $p = Join-Path $Root "$sub\$(Stamp)_$name"
    if (Test-Path $p) { $p = "$p`_$((Get-Date).ToString('ss'))" }
    New-Item -ItemType Directory -Path $p | Out-Null
    return $p
}

function RunExe([string[]]$a) {
    & $Exe @a
    if ($LASTEXITCODE -ne 0) { throw "MoonPhaseValidate завершился с кодом $LASTEXITCODE" }
}

function Test-Kit {
    $ok = $true
    Say '== Проверка комплекта ==' 'Cyan'
    if (Test-Path $Exe) {
        $h = (Get-FileHash $Exe -Algorithm SHA256).Hash.ToLower()
        $want = (Get-Content -Encoding UTF8 (Join-Path $Kit 'bin\SHA256.txt') | Where-Object { $_ -match 'MoonPhaseValidate.exe' } | ForEach-Object { ($_ -split '\s+')[0].TrimStart('*') }) | Select-Object -First 1
        if ($want -and $h -eq $want) { Say "  [ok] стенд MoonPhaseValidate.exe ($($h.Substring(0,8)))" 'Green' }
        else { Say "  [!!] стенд: SHA-256 не совпадает с bin\SHA256.txt" 'Red'; $ok = $false }
    } else { Say '  [!!] нет bin\MoonPhaseValidate.exe' 'Red'; $ok = $false }
    if (Test-Path $Vst3) { Say '  [ok] плагин VST3 в bin\plugin' 'Green' } else { Say '  [!!] нет bin\plugin\MOON PHASE.vst3' 'Red'; $ok = $false }
    if (Test-Path $Alone) { Say '  [ok] плагин Standalone в bin\plugin' 'Green' } else { Say '  [--] нет Standalone (не обязателен)' 'Yellow' }
    try { $v = & $Py --version 2>&1; Say "  [ok] $v" 'Green' } catch { Say '  [!!] Python не найден (нужен 3.10+ с python.org, галочка Add to PATH)' 'Red'; $ok = $false }
    $inst = 'C:\Program Files\Common Files\VST3\MOON PHASE.vst3'
    if (Test-Path $inst) { Say "  [ok] плагин установлен: $inst" 'Green' } else { Say '  [--] плагин в систему не установлен (пункт меню 8)' 'Yellow' }
    Say "  кейсов в input: $((Cases).Count)"
    if ($ok) { Say 'Комплект готов.' 'Green' } else { Say 'Комплект НЕ готов: см. [!!] выше.' 'Red' }
}

function New-KitCase {
    $name = if ($Name) { $Name } else { Read-Host 'Имя кейса (латиница, цифры, _ или -; например song01_kick_bass)' }
    $kick = if ($Kick) { $Kick } else { PickFile 'Выберите WAV бочки (Kick)' }
    $bass = if ($Bass) { $Bass } else { PickFile 'Выберите WAV баса (Bass) - тот же проект, тот же старт, та же длина' }
    & powershell -ExecutionPolicy Bypass -NoProfile -File (Join-Path $Root 'tools\new_case.ps1') -Name $name -Kick $kick -Bass $bass
    if ($LASTEXITCODE -ne 0) { throw 'Кейс не создан' }
}

function Invoke-KitStage($stage) {
    $case = if ($Case) { $Case } else { PickFromList (Cases) "Номер кейса для этапа $stage" }
    $out = NewOut 'runs' "kit-$(ExeTag)_$($stage)_$case"
    Say "Этап $stage, кейс $case -> $out" 'Cyan'
    Say 'Идёт расчёт (обычно 1-4 минуты)...'
    RunExe @('run', (Join-Path $Root 'input'), $out, '--stage', $stage, '--case', $case)
    $cfg = if ($stage -eq 'TA') { 'T1_w1' } else { 'T2_follow' }
    & $Py -I (Join-Path $Root 'tools\per_hit_notes.py') (Join-Path $out $case) $cfg | Out-File -Encoding utf8 (Join-Path $out "$cfg`_by_note.md")
    & $Py -I (Join-Path $Kit 'tools\summarize.py') $out
    Say "Готово. Сводка: $out\SUMMARY.md" 'Green'
    Say 'Не забудьте: метрики фиксируются до прослушивания; затем пункт меню 5 (слепое A/B).'
    if (-not $Case) { Start-Process explorer.exe $out }
}

function Measure-DawRender {
    Say 'Измерение рендера из DAW: бочка, бас ДО плагина, бас ПОСЛЕ плагина (все три из одного проекта, с одного старта).' 'Cyan'
    $kick = if ($Kick) { $Kick } else { PickFile 'WAV бочки (Kick)' }
    $before = if ($Before) { $Before } else { PickFile 'WAV баса ДО обработки (плагин выключен/BYPASS)' }
    $after = if ($After) { $After } else { PickFile 'WAV баса ПОСЛЕ обработки MOON PHASE (рендер из DAW)' }
    $label = if ($Label) { $Label } else { Read-Host 'Короткая метка (например song01_TA_daw)' }
    if ($label -notmatch '^[A-Za-z0-9_\-]+$') { throw 'Метка: латиница, цифры, _ или -' }
    $out = NewOut 'daw' $label
    RunExe @('measure', $kick, $before, $after, $out, $label)
    & $Py -I (Join-Path $Kit 'tools\summarize.py') $out
    Say "Готово: $out\SUMMARY.md" 'Green'
    if (-not $Label) { Start-Process explorer.exe $out }
}

function New-ABSet {
    Say 'Слепое A/B (громкость выравнивается по BS.1770)' 'Cyan'
    Say '  1) из прогона этапа TA:     исходник  против  T1_w1'
    Say '  2) из прогона этапа FOLLOW: T1_w1     против  T2 (FOLLOW)'
    Say '  3) любые два WAV (например рендеры из DAW)'
    $m = if ($Mode) { $Mode } else { Read-Host 'Выбор' }
    if ($m -eq '1' -or $m -eq '2') {
        $tag = if ($m -eq '1') { '_TA_' } else { '_FOLLOW_' }
        $runs = @(Get-ChildItem (Join-Path $Root 'runs') -Directory | Where-Object { $_.Name -like "*$tag*" } | Sort-Object Name -Descending | ForEach-Object { $_.Name })
        $run = if ($Run) { $Run } else { PickFromList $runs 'Номер прогона' }
        $caseDir = @(Get-ChildItem (Join-Path $Root "runs\$run") -Directory)[0].FullName
        if ($m -eq '1') { $f1 = Join-Path $caseDir 'in_sum.wav'; $f2 = Join-Path $caseDir 'T1_w1_sum.wav' }
        else { $f1 = Join-Path $caseDir 'T1_w1_sum.wav'; $f2 = Join-Path $caseDir 'T2_sum.wav' }
        $label = "$run"
    } elseif ($m -eq '3') {
        $f1 = if ($File1) { $File1 } else { PickFile 'Первый WAV' }; $f2 = if ($File2) { $File2 } else { PickFile 'Второй WAV' }
        $label = if ($Label) { $Label } else { Read-Host 'Метка сравнения (латиница)' }
    } else { throw 'Неверный выбор' }
    foreach ($f in @($f1, $f2)) { if (-not (Test-Path $f)) { throw "Нет файла: $f" } }
    $out = Join-Path $Root "listening\$(Stamp)_$label"
    Say 'Выравниваю громкость (до минуты)...'
    & $Py -I (Join-Path $Kit 'tools\abset.py') $f1 $f2 $out $label
    if ($LASTEXITCODE -ne 0) { throw 'A/B-набор не создан' }
    Say "Готово: $out" 'Green'
    Say 'Слушайте A.wav и B.wav, заполните ANSWERS.md. key.json НЕ открывайте. Потом пункт меню 6.' 'Yellow'
    if (-not $Mode) { Start-Process explorer.exe $out }
}

function Show-ABResult {
    $sets = @(Get-ChildItem (Join-Path $Root 'listening') -Directory -ErrorAction SilentlyContinue | Sort-Object Name -Descending | ForEach-Object { $_.Name })
    $s = if ($Set) { $Set } else { PickFromList $sets 'Номер A/B-набора' }
    & $Py -I (Join-Path $Kit 'tools\abreveal.py') (Join-Path $Root "listening\$s")
}

function Install-KitPlugin {
    $dst = 'C:\Program Files\Common Files\VST3'
    Say "Скопировать плагин в $dst (нужны права администратора, Windows спросит подтверждение)?" 'Yellow'
    if ((Read-Host 'y/n') -ne 'y') { return }
    $cmd = "New-Item -ItemType Directory -Force -Path '$dst' | Out-Null; Copy-Item -Recurse -Force -LiteralPath '$Vst3' -Destination '$dst'"
    Start-Process powershell -Verb RunAs -Wait -ArgumentList '-NoProfile', '-Command', $cmd
    if (Test-Path "$dst\MOON PHASE.vst3") { Say 'Установлено. В DAW выполните пересканирование плагинов.' 'Green' } else { Say 'Не установлено.' 'Red' }
}

function Export-KitResults {
    # ZIP with summaries, metrics, answers and results (no WAV) for sending; the folders themselves stay as they are
    $dst = Join-Path $Root 'outbox'
    New-Item -ItemType Directory -Force -Path $dst | Out-Null
    $zip = Join-Path $dst "results_$(Stamp).zip"
    $tmp = Join-Path $env:TEMP "moonphase_export_$(Get-Random)"
    New-Item -ItemType Directory -Path $tmp | Out-Null
    foreach ($sub in @('runs', 'daw', 'listening')) {
        $src = Join-Path $Root $sub
        if (-not (Test-Path $src)) { continue }
        Get-ChildItem $src -Recurse -File | Where-Object { $_.Extension -notin @('.wav', '.aif', '.aiff') -and $_.Name -ne 'key.json' -or ($_.Name -eq 'key.json' -and (Test-Path (Join-Path $_.DirectoryName 'RESULT.md'))) } | ForEach-Object {
            $rel = $_.FullName.Substring($Root.Length + 1)
            $to = Join-Path $tmp $rel
            New-Item -ItemType Directory -Force -Path (Split-Path $to) | Out-Null
            Copy-Item -LiteralPath $_.FullName -Destination $to
        }
    }
    Copy-Item (Join-Path $Root 'input\manifest.csv') $tmp -ErrorAction SilentlyContinue
    Compress-Archive -Path (Join-Path $tmp '*') -DestinationPath $zip
    Remove-Item -Recurse -Force $tmp
    Say "Готово: $zip (без WAV; ключи A/B только для раскрытых наборов)" 'Green'
    Start-Process explorer.exe $dst
}

function Show-KitMenu {
    while ($true) {
        Say ''
        Say '=== MOON PHASE: проверка на реальном аудио (Windows) ===' 'Cyan'
        Say '  1) Проверить комплект'
        Say '  2) Новый кейс (выбрать WAV бочки и баса)'
        Say '  3) Этап TA: TRACK ALIGN без FOLLOW (измерения)'
        Say '  4) Этап FOLLOW отдельно (измерения)'
        Say '  5) Слепое A/B: собрать набор для прослушивания'
        Say '  6) Слепое A/B: раскрыть результат после ответа'
        Say '  7) Измерить рендер из DAW (бочка + бас до + бас после)'
        Say '  8) Установить плагин VST3 в систему'
        Say '  9) Открыть папку с результатами'
        Say ' 10) Упаковать результаты для отправки (ZIP без WAV)'
        Say '  0) Выход'
        $c = Read-Host 'Пункт'
        try {
            switch ($c) {
                '1' { Test-Kit } '2' { New-KitCase } '3' { Invoke-KitStage 'TA' } '4' { Invoke-KitStage 'FOLLOW' } '5' { New-ABSet } '6' { Show-ABResult }
                '7' { Measure-DawRender } '8' { Install-KitPlugin } '9' { Start-Process explorer.exe $Root } '10' { Export-KitResults } '0' { return }
                default { Say 'Нет такого пункта' 'Yellow' }
            }
        } catch { Say "Ошибка: $($_.Exception.Message)" 'Red' }
    }
}

switch ($Action) {
    ''        { Show-KitMenu }
    'check'   { Test-Kit }   'newcase' { New-KitCase } 'ta' { Invoke-KitStage 'TA' } 'follow' { Invoke-KitStage 'FOLLOW' }
    'measure' { Measure-DawRender } 'ab' { New-ABSet } 'reveal' { Show-ABResult } 'install' { Install-KitPlugin } 'open' { Start-Process explorer.exe $Root } 'export' { Export-KitResults }
    default   { Say "Неизвестное действие: $Action" 'Red' }
}
