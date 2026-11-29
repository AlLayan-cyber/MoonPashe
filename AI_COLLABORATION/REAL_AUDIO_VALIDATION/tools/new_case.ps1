# Creates a real-audio case folder for MoonPhaseValidate (protocol v1.3.1, section 2).
#
#   powershell -ExecutionPolicy Bypass -File tools\new_case.ps1 -Name song01_kick_bass -Kick "D:\stems\kick.wav" -Bass "D:\stems\bass.wav"
#   powershell -ExecutionPolicy Bypass -File tools\new_case.ps1 -Name song01_bass_stereo -Stereo "D:\stems\bass.wav"
#
# Copies the WAV files into input\<Name>\ (the originals are not touched), writes case.txt (UTF-8)
# and rebuilds input\manifest.csv with SHA-256 of every WAV. The WAV files stay local (.gitignore).
param(
    [Parameter(Mandatory = $true)][string]$Name,
    [string]$Kick,
    [string]$Bass,
    [string]$Stereo
)
$ErrorActionPreference = 'Stop'
if ($Name -notmatch '^[A-Za-z0-9_\-]+$') { throw "Name: Latin letters, digits, '_' or '-' only (got '$Name')" }
if (-not $Kick -and -not $Bass -and -not $Stereo) { throw 'Give -Kick and -Bass (stages TA/FOLLOW) and/or -Stereo (stage STEREO)' }
if (($Kick -and -not $Bass) -or ($Bass -and -not $Kick)) { throw 'Stages TA/FOLLOW need both -Kick and -Bass' }

$root = Split-Path -Parent $PSScriptRoot
$dir = Join-Path $root "input\$Name"
if (Test-Path $dir) { throw "Case '$Name' already exists: $dir (cases are never overwritten)" }
New-Item -ItemType Directory -Path $dir | Out-Null

$lines = @()
foreach ($pair in @(@('kick', $Kick), @('bass', $Bass), @('stereo', $Stereo))) {
    $role = $pair[0]; $src = $pair[1]
    if (-not $src) { continue }
    if (-not (Test-Path -LiteralPath $src)) { throw "File not found: $src" }
    if ([IO.Path]::GetExtension($src).ToLower() -ne '.wav') { throw "Not a .wav file: $src" }
    $dst = Join-Path $dir "$role.wav"
    Copy-Item -LiteralPath $src -Destination $dst
    $lines += "$role=$role.wav"
    $lines += "# source of ${role}: $([IO.Path]::GetFileName($src).Replace("=", "_"))"
}
[IO.File]::WriteAllLines((Join-Path $dir 'case.txt'), $lines, (New-Object Text.UTF8Encoding($false)))

python -I (Join-Path $PSScriptRoot 'manifest.py')
Write-Host "case created: $dir"
Get-Content -Encoding UTF8 -LiteralPath (Join-Path $dir 'case.txt')
