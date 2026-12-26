# Drives a tractor through a vineyard of the real map with all modules connected, saves, changes what is broken and loads. Without a window.
#   tools\test-fields-break.ps1 [-Runs level15,level25,slope15,slope25]
# The number is the speed in km/h at the first row. Results in build\fields\break_<run>.txt. Needs a built HoamatEditor target. The saves of the player are not touched.
param([string]$Engine = '', [string]$Runs = 'level15,level25,slope15,slope25')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue 'test' $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
$out = "$root\build\fields"
New-Item -ItemType Directory -Force $out | Out-Null
# x/z in metres of a vineyard with free ground beside it
$places = @{ level = '-3672.3/16895.7'; slope = '-5147.8/19469.6' }
$failed = 0
foreach ($name in $Runs -split ',') {
    if ($name -notmatch '^(level|slope)(\d+)$') { throw "Unknown run $name" }
    $place = $places[$Matches[1]]
    $speed = $Matches[2]
    $report = "$out\break_$name.txt"
    $log = "$out\break_$name.log"
    Remove-Item $report -ErrorAction SilentlyContinue
    $run = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -PassThru -ArgumentList @("`"$root\game\Hoamat.uproject`"", '/Game/Hoamat/Maps/L_AuerMontan', '-game', '-unattended', '-nosplash', '-nosound', '-nullrhi',
        '-multiprocess', '-UseFixedTimeStep', '-FPS=60', "-HoamatFieldsBreakTest=`"$($report -replace '\\', '/')`"", "-HoamatFieldsAt=$place", "-HoamatFieldsKmh=$speed", "-abslog=`"$log`"")
    $run.PriorityClass = 'BelowNormal'
    if (-not $run.WaitForExit(270000)) { $run.Kill(); throw "Stopped after four and a half minutes, see $log" }
    if (Select-String -Path $log -Pattern 'Fatal error|Critical error|Assertion failed' -Quiet) { throw "Unreal crashed, see $log" }
    if (-not (Test-Path $report)) { throw "No report, see $log" }
    $lines = Get-Content $report -Encoding UTF8
    "== $name"
    $lines
    if ($lines[-1] -notlike '0 of *') { $failed += 1 }
}
if ($failed) { exit 1 }
