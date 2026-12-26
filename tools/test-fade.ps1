# Looks whether the picture is black while time or place jumps and after a game is loaded, and whether the player is safe then.
#   tools\test-fade.ps1 [-Look]
# Without a window, but it has to render: the black advances only while it is drawn. -Look takes larger pictures. Results in build\fade-test.
param([switch]$Look, [int]$Minutes = 4, [string]$Engine = '')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue 'render' $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
$out = "$root\build\fade-test$(if ($Look) { '\look' })"
New-Item -ItemType Directory -Force $out | Out-Null
$report = "$out\report.txt"
$log = "$out\test.log"
Remove-Item $report, "$out\*.png" -ErrorAction SilentlyContinue
$arguments = @("`"$root\game\Hoamat.uproject`"", '/Game/Hoamat/Maps/L_AuerMontan', '-game', '-unattended', '-nosplash', '-nosound',
    "-HoamatFadeTest=`"$($report -replace '\\', '/')`"", "-abslog=`"$log`"")
$arguments += '-RenderOffscreen', '-windowed'
$arguments += if ($Look) { '-ResX=1280', '-ResY=720' } else { '-ResX=640', '-ResY=360' }
$game = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -PassThru -ArgumentList $arguments
$null = $game.Handle
$game.PriorityClass = 'BelowNormal'
if (-not $game.WaitForExit($Minutes * 60000)) { $game.Kill(); throw "Stopped after $Minutes minutes, see $log" }
if (-not (Test-Path $report)) { throw "No report, see $log" }
Get-Content $report -Encoding UTF8
Select-String $log -Pattern 'LogHoamat\w*: (Warning|Error)|Fatal error|Assertion failed|Ensure condition' | ForEach-Object Line
if ((Select-String $report -Pattern '^FAIL' -Quiet) -or (Select-String $log -Pattern 'Fatal error|Assertion failed|Ensure condition' -Quiet)) { exit 1 }
exit 0
