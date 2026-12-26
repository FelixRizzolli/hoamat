# Uses the interface in the running game with real keys, gamepad buttons, sticks and clicks. All in one start of the game.
#   tools\test-ui.ps1            checks: navigation, focus, settings, keys, map, texts that do not fit
#   tools\test-ui.ps1 -Shots     and saves a picture of every screen, for each variant in -Set
#   tools\test-ui.ps1 -Play      and at last a new game in the real world: drives, saves, loads
# A variant has a name (the folder of its pictures), settings and a size; variants are separated by a semicolon.
# Result in build\ui. Needs a built HoamatEditor target. Saves and settings of the player are not touched.
[CmdletBinding(PositionalBinding = $false)]
param([switch]$Shots, [switch]$Play, 
    [string]$Set = 'name=de;name=it,language=it,ui_scale=1.3;name=en,language=en,high_contrast=1,size=1280x720;name=de150,ui_scale=1.5',
    [string]$Name = 'all', [int]$TimeoutMinutes = 9, [string]$Engine = '')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue 'render' $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
$out = "$root\build\ui"
New-Item -ItemType Directory -Force $out | Out-Null
$report = "$out\test-$Name.txt"
$log = "$out\test-$Name.log"
Remove-Item $report -ErrorAction SilentlyContinue
# without a map: the game starts as the player starts it, with the title
$arguments = @("`"$root\game\Hoamat.uproject`"", '-game', '-RenderOffscreen', '-windowed', '-ResX=1920', '-ResY=1080', '-ForceRes', '-unattended',
    '-nosplash', '-nosound', "-HoamatUiTest=`"$($report -replace '\\', '/')`"", "-abslog=`"$log`"")
if ($Shots) {
    $pictures = "$out\shots\$Name"
    New-Item -ItemType Directory -Force $pictures | Out-Null
    Get-ChildItem $pictures -Recurse -Filter *.png | Remove-Item
    $arguments += "-HoamatUiShots=`"$($pictures -replace '\\', '/')`"", "-HoamatUiSet=`"$Set`""
}
if ($Play) { $arguments += '-HoamatUiPlay' }
$run = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -PassThru -ArgumentList $arguments
$handle = $run.Handle # without this the exit code is lost
$run.PriorityClass = 'BelowNormal'
if (-not $run.WaitForExit($TimeoutMinutes * 60000)) {
    $run.Kill()
    throw "Not finished after $TimeoutMinutes minutes, see $log"
}
Select-String -Path $log -Pattern 'UI FAIL|LogHoamatUi: (Error|Warning)|Fatal error|Assertion failed|Ensure condition' | ForEach-Object Line | Select-Object -First 40
if (-not (Test-Path $report)) { throw "No report, see $log" }
Get-Content $report -Encoding UTF8
if ($Shots) { Get-ChildItem $pictures -Recurse -Filter *.png | ForEach-Object FullName }
exit [int](-not (Select-String -Path $report -Pattern '^0 checks failed' -Quiet))
