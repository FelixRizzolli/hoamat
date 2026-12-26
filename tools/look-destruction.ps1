# Plays the scenes of the destruction without a window, takes pictures and measures. Pictures: build\destruction\look
#   tools\look-destruction.ps1
param([string]$Engine = '', [int]$Seconds = 540)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue 'render' $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
$out = "$root\build\destruction"
New-Item -ItemType Directory -Force $out | Out-Null
$look = "$out\look"
New-Item -ItemType Directory -Force $look | Out-Null
$log = "$out\look.log"
$run = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -PassThru -ArgumentList @("`"$root\game\Hoamat.uproject`"", '/Engine/Maps/Entry?game=/Script/Engine.GameModeBase', '-game',
    "-HoamatBreakStage=`"$($look -replace '\\', '/')`"", '-RenderOffscreen', '-ResX=1600', '-ResY=900', '-unattended', '-nosplash', '-nosound', '-multiprocess', '-HoamatAlone', "-abslog=`"$log`"")
$run.PriorityClass = 'BelowNormal'
if (-not $run.WaitForExit($Seconds * 1000)) { $run.Kill(); Write-Host 'Stopped, it took too long' }
$lines = Select-String -Path $log -Pattern 'HOAMAT |LogHoamatDestruction: (Warning|Error)|Fatal error|Assertion|Ensure' | ForEach-Object { $_.Line -replace '^\[[^\]]*\]\[[^\]]*\]', '' }
$lines
if (Select-String -Path $log -Pattern 'Fatal error|Critical error|Assertion failed' -Quiet) { throw "Unreal crashed, see $log" }
if (-not ($lines -match 'HOAMAT stage finished')) { throw "The scenes did not finish, see $log" }
