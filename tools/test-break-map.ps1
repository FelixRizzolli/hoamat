# Drives the Golf into a lamp and a sign of the real map in Play in Editor, saves and loads. Without a window.
#   tools\test-break-map.ps1 [-Measure] [-Only delineator,lamp_2] [-Traffic]
# -Measure waits until the PC has nothing else to do and checks only the time of the frames in which something breaks.
# -Only drives only into these things and tells more about the way there.
# No traffic, else a car on the road may stop the Golf before it comes to the thing. -Traffic lets it run.
# Results and pictures in build\break-map. Needs a built HoamatEditor target and build\auer-montan\roads.json.
param([switch]$Measure, [string]$Only = '', [switch]$Traffic, [string]$Engine = '')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue $(if ($Measure) { 'benchmark' } else { 'render' }) $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
$out = "$root\build\break-map"
New-Item -ItemType Directory -Force $out | Out-Null
$env:HOAMAT_OUT = $out -replace '\\', '/'
$env:HOAMAT_ROADS = "$root/build/auer-montan/roads.json" -replace '\\', '/'
$env:HOAMAT_MEASURE = if ($Measure) { '1' } else { '' }
$env:HOAMAT_ONLY = $Only
$log = "$out\test.log"
$arguments = @(
    "`"$root\game\Hoamat.uproject`"", '/Game/Hoamat/Maps/L_AuerMontan', '-ExecCmds="py test_break_map.py"', '-RenderOffscreen',
    '-unattended', '-nosplash', '-UseFixedTimeStep', '-FPS=60', "-abslog=`"$log`"")
if (-not $Traffic) { $arguments += '-HoamatTraffic=off' }
$run = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -PassThru -ArgumentList $arguments
if (-not $run.WaitForExit(1500000)) { $run.Kill(); throw "Stopped after 25 minutes, see $log" }
Select-String -Path $log -Pattern 'HOAMAT |LogPython: Error|LogHoamat\w+: (Warning|Error)' | ForEach-Object { $_.Line -replace '^\[[^\]]*\]\[[^\]]*\]', '' }
if (Select-String -Path $log -Pattern 'Fatal error|Critical error|Assertion failed' -Quiet) { throw "Unreal crashed, see $log" }
if (-not (Select-String -Path $log -Pattern 'HOAMAT done' -Quiet)) { throw "The test did not finish, see $log" }
if (Select-String -Path $log -Pattern 'HOAMAT FAIL' -Quiet) { Write-Host "Checks failed, see $log"; exit 1 }
