# Breaks things in the running game with all modules connected, saves, changes them and loads. Without a window.
#   tools\test-broken.ps1
# Result in build\destruction\broken.txt. Needs a built HoamatEditor target. The saves of the player are not touched.
param([string]$Engine = '')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue 'test' $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
$out = "$root\build\destruction"
New-Item -ItemType Directory -Force $out | Out-Null
$report = "$out\broken.txt"
$log = "$out\broken.log"
Remove-Item $report -ErrorAction SilentlyContinue
$run = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -PassThru -ArgumentList @("`"$root\game\Hoamat.uproject`"", '/Engine/Maps/Entry', '-game', '-unattended', '-nosplash', '-nosound', '-nullrhi',
    '-multiprocess', '-UseFixedTimeStep', '-FPS=60', "-HoamatBrokenTest=`"$($report -replace '\\', '/')`"", "-abslog=`"$log`"")
if (-not $run.WaitForExit(400000)) { $run.Kill(); throw "Stopped after seven minutes, see $log" }
if (Select-String -Path $log -Pattern 'Fatal error|Critical error|Assertion failed' -Quiet) { throw "Unreal crashed, see $log" }
if (-not (Test-Path $report)) { throw "No report, see $log" }
$lines = Get-Content $report -Encoding UTF8
$lines
if ($lines[-1] -notlike '0 of *') { exit 1 }
