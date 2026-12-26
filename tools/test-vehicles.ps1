# Drives every vehicle in Play in Editor without a window and logs the results.
#   tools\test-vehicles.ps1 [-Only Golf|Fendt|Ape|...] [-Look]
# -Runs routes drives whole routes (python pipeline/routes.py first), -Runs routes:bozen only one.
# -Runs village,steep,straight limits the drives and skips the key presses.
# -Runs views takes pictures from the places in build\<area>\views.json.
# -Look only takes the screenshots of the standing vehicles. Needs a built HoamatEditor target and
# build\auer-montan\roads.json. Another map: -Area ss48 -Map /Game/Hoamat/Test/ss48/Maps/L_Ss48.
param([string]$Engine = '', [string]$Only = 'all', [switch]$Look, [string]$Runs = '', [string]$Area = 'auer-montan', [string]$Map = '/Game/Hoamat/Maps/L_AuerMontan',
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
$editor = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -PassThru -ArgumentList @(
    "`"$root\game\Hoamat.uproject`"", $Map, '-ExecCmds="py test_vehicles.py"', '-RenderOffscreen',
    '-unattended', '-nosplash', '-UseFixedTimeStep', '-FPS=60', "-abslog=`"$log`"")
# not -Wait, which also waits for helper programs the editor leaves running
if (-not $editor.WaitForExit($Minutes * 60000)) { Stop-Process -Id $editor.Id -Force; Write-Host "Stopped after $Minutes minutes" }
Select-String -Path $log -Pattern 'HOAMAT |LogPython: Error' | ForEach-Object Line
if (-not (Select-String -Path $log -Pattern 'HOAMAT done' -Quiet)) { throw "Test failed, see $log" }
if (Select-String -Path $log -Pattern 'HOAMAT FAIL' -Quiet) { Write-Host "Checks failed, see $log"; exit 1 }
