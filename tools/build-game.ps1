# Compiles the game through the queue of this PC.
#   tools\build-game.ps1                    the editor target, needed for all tests
#   tools\build-game.ps1 -Target Hoamat     the game itself
param([string]$Target = 'HoamatEditor', [string]$Configuration = 'Development', [string]$Engine = '')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue 'build' $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
& "$Engine\Engine\Build\BatchFiles\Build.bat" $Target Win64 $Configuration "-Project=$root\game\Hoamat.uproject" -WaitMutex
exit $LASTEXITCODE
