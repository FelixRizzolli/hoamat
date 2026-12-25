# Drives a tractor through a vineyard of the real map with all modules connected, saves, changes what is broken and loads. Without a window.
#   tools\test-fields-break.ps1
# Result in build\fields\break.txt. Needs a built HoamatEditor target. The saves of the player are not touched.
param([string]$Engine = '')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
$out = "$root\build\fields"
New-Item -ItemType Directory -Force $out | Out-Null
$report = "$out\break.txt"
$log = "$out\break.log"
Remove-Item $report -ErrorAction SilentlyContinue
$run = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -PassThru -ArgumentList @("`"$root\game\Hoamat.uproject`"", '/Game/Hoamat/Maps/L_AuerMontan', '-game', '-unattended', '-nosplash', '-nosound', '-nullrhi',
    '-multiprocess', '-UseFixedTimeStep', '-FPS=60', "-HoamatFieldsBreakTest=`"$($report -replace '\\', '/')`"", "-abslog=`"$log`"")
$run.PriorityClass = 'BelowNormal'
if (-not $run.WaitForExit(540000)) { $run.Kill(); throw "Stopped after nine minutes, see $log" }
if (Select-String -Path $log -Pattern 'Fatal error|Critical error|Assertion failed' -Quiet) { throw "Unreal crashed, see $log" }
if (-not (Test-Path $report)) { throw "No report, see $log" }
$lines = Get-Content $report -Encoding UTF8
$lines
if ($lines[-1] -notlike '0 of *') { exit 1 }
