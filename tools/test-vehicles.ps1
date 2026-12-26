# Drives every vehicle in Play in Editor without a window and logs the results.
#   tools\test-vehicles.ps1 [-Only Golf,Fendt,...] [-Runs core|stand,village,steep,straight,keys] [-Look]
# -Runs core is the short check for every merge: each vehicle stands, steers, drives, turns and brakes once.
# Without -Runs all parts but core run, over 10 minutes. Better one job for each part:
#   vehicles or their models changed: all parts. Roads or map: village,steep and straight. Keys or player: keys.
#   Traffic: core -Traffic, then the driver of the test may hit a car, it does not look out.
# There is no traffic without -Traffic.
# -Runs routes drives whole routes (python pipeline/routes.py first), -Runs routes:bozen only one.
# -Runs views takes pictures from the places in build\<area>\views.json.
# -Look only takes the screenshots of the standing vehicles. Needs a built HoamatEditor target and
# build\auer-montan\roads.json. Another map: -Area ss48 -Map /Game/Hoamat/Test/ss48/Maps/L_Ss48.
param([string]$Engine = '', [string]$Only = 'all', [switch]$Look, [switch]$Traffic, [string]$Runs = '', [string]$Area = 'auer-montan', [string]$Map = '/Game/Hoamat/Maps/L_AuerMontan',
    [int]$Minutes = 60)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue 'render' $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
$out = "$root\build\vehicle-test"
New-Item -ItemType Directory -Force $out | Out-Null
$env:HOAMAT_OUT = $out -replace '\\', '/'
$env:HOAMAT_ROADS = "$root/build/$Area/roads.json" -replace '\\', '/'
$env:HOAMAT_ONLY = $Only
$env:HOAMAT_RUNS = $Runs
$env:HOAMAT_LOOK = if ($Look) { '1' } else { '' }
$log = "$out\test.log"
$more = if ($Traffic) { '' } else { '-HoamatTraffic=off' }
$editor = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -PassThru -ArgumentList @(
    "`"$root\game\Hoamat.uproject`"", $Map, '-ExecCmds="py test_vehicles.py"', '-RenderOffscreen',
    '-unattended', '-nosplash', '-UseFixedTimeStep', '-FPS=60', "-abslog=`"$log`"", "$more ")
# not -Wait, which also waits for helper programs the editor leaves running
if (-not $editor.WaitForExit($Minutes * 60000)) { Stop-Process -Id $editor.Id -Force; Write-Host "Stopped after $Minutes minutes" }
Select-String -Path $log -Pattern 'HOAMAT |LogPython: Error' | ForEach-Object Line
if (-not (Select-String -Path $log -Pattern 'HOAMAT done' -Quiet)) { throw "Test failed, see $log" }
if (Select-String -Path $log -Pattern 'HOAMAT FAIL' -Quiet) { Write-Host "Checks failed, see $log"; exit 1 }
