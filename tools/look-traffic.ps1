# Starts the game without a window, visits some places in the traffic, measures it and takes pictures.
#   tools\look-traffic.ps1 [-Part 1|2|3|4] [-Full] [-Together]
# -Part 1: places and times, 2: bus, fire engine, crash, panic, police, a trip, 3: frame time with 30 light vehicles in view,
# 4: parked two-wheelers and a street at night, only with -Together. -Full: always 150 vehicles and 200 persons
# -Together: with the other modules; without it the traffic is alone, as its numbers need it
# Needs a built HoamatEditor target and the material made by Content/Python/import_traffic.py.
param([string]$Engine = '', [int]$Part = 0, [switch]$Full, [switch]$Together)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
$out = "$root\build\traffic-look"
New-Item -ItemType Directory -Force $out | Out-Null
$log = "$out\look.log"
$list = @("`"$root\game\Hoamat.uproject`"", '/Game/Hoamat/Maps/L_AuerMontan', '-game', "-HoamatTrafficTour=`"$($out -replace '\\', '/')`"",
    '-RenderOffscreen', '-ResX=1600', '-ResY=900', '-unattended', '-nosplash', '-nosound', "-abslog=`"$log`"")
if ($Part) { $list += "-HoamatTrafficTourPart=$Part" }
if (-not $Together) { $list += '-HoamatAlone' }
if ($Full) { $list += '-HoamatTrafficFull' }
$run = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -PassThru -ArgumentList $list
$run.PriorityClass = 'BelowNormal'
if (-not $run.WaitForExit(560000)) { $run.Kill(); Write-Host 'Stopped after nine minutes' }
$lines = Select-String -Path $log -Pattern 'HOAMAT |Traffic: |LogHoamatTogether|Fatal error|Critical error|Assertion' | ForEach-Object Line
$lines
if (-not ($lines -match 'HOAMAT tour done')) { throw "The tour did not finish, see $log" }
if ($lines -match 'HOAMAT tour FAIL|Fatal error|Critical error|Assertion failed') { exit 1 }
