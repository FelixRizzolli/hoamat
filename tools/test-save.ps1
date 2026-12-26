# Checks saving, loading, damaged and old files, the settings and the keys in the running game, without a window.
#   tools\test-save.ps1                 on an empty map, without graphics
#   tools\test-save.ps1 -Render         the same with pictures (offscreen)
#   tools\test-save.ps1 -Map /Game/Hoamat/Maps/L_AuerMontan     on the real map
# Result in build\save\test.txt. Needs a built HoamatEditor target. The saves of the player are not touched.
[CmdletBinding(PositionalBinding = $false)]
param([switch]$Render, [string]$Map = '/Engine/Maps/Entry', [int]$TimeoutMinutes = 15, [string]$Engine = '')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue $(if ($Render) { 'render' } else { 'test' }) $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
$out = "$root\build\save"
New-Item -ItemType Directory -Force $out | Out-Null
$report = "$out\test.txt"
$log = "$out\test.log"
Remove-Item $report -ErrorAction SilentlyContinue
$arguments = @("`"$root\game\Hoamat.uproject`"", $Map, '-game', '-unattended', '-nosplash', '-nosound', '-windowed', '-ResX=1280', '-ResY=720', '-RenderOffscreen',
    "-HoamatSaveTest=`"$($report -replace '\\', '/')`"", "-abslog=`"$log`"")
if (-not $Render) { $arguments += '-nullrhi', '-UseFixedTimeStep', '-FPS=60' }
$run = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -PassThru -ArgumentList $arguments
$handle = $run.Handle # without this the exit code is lost
if (-not $run.WaitForExit($TimeoutMinutes * 60000)) {
    $run.Kill()
    throw "Not finished after $TimeoutMinutes minutes, see $log"
}
Select-String -Path $log -Pattern 'SAVE FAIL|LogHoamatSave: (Error|Warning)|Fatal error|Assertion failed|Ensure condition' | ForEach-Object Line | Select-Object -First 40
if (-not (Test-Path $report)) { throw "No report, see $log" }
$lines = Get-Content $report -Encoding UTF8
$lines
if ($lines[-1] -notlike '0 of *') { exit 1 }
