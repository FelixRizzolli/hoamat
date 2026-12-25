# Walks a person over a course that is built in code, without a window, and writes the results to
# build\walk-test\report.txt.
#   tools\test-walking.ps1 [-Only slope,Golf] [-Look]
# -Only takes the cases whose name contains one of the words, -Look also takes screenshots.
# -Map /Game/Hoamat/Maps/L_AuerMontan gets out of a car on the real road and walks into the meadow instead.
# Needs a built HoamatEditor target, the mannequin (tools\get-mannequin.ps1) and the LFS files of the vehicles.
param([string]$Engine = '', [string]$Only = '', [switch]$Look, [string]$Map = '/Engine/Maps/Entry', [int]$Minutes = 12)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue $(if ($Look) { 'render' } else { 'test' }) $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
$out = "$root\build\walk-test"
New-Item -ItemType Directory -Force $out | Out-Null
Remove-Item "$out\report.txt" -ErrorAction SilentlyContinue
$log = "$out\test.log"
$arguments = @("`"$root\game\Hoamat.uproject`"", "`"${Map}?game=/Script/Hoamat.HoamatWalkTest`"", '-game',
    '-unattended', '-nosplash', '-nosound', '-LogCmds="LogTemp Verbose"', '-UseFixedTimeStep', '-FPS=60',
    "-WalkOut=`"$($out -replace '\\', '/')`"", "-abslog=`"$log`"")
if ($Only) { $arguments += "-WalkOnly=`"$Only`"" }
if ($Look) { $arguments += '-WalkLook', '-RenderOffscreen', '-ResX=1280', '-ResY=720' } else { $arguments += '-nullrhi' }
$game = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -PassThru -ArgumentList $arguments
$game.PriorityClass = 'BelowNormal'
if (-not $game.WaitForExit($Minutes * 60000)) { $game.Kill(); throw "Stopped after $Minutes minutes, see $log" }
if (-not (Test-Path "$out\report.txt")) { throw "No report, see $log" }
Get-Content "$out\report.txt"
if (-not (Select-String "$out\report.txt" -Pattern 'WALK done' -Quiet)) { throw "Test failed, see $log" }
if (Select-String "$out\report.txt" -Pattern '^FAIL' -Quiet) { exit 1 }
