# Runs the character creator by itself: the automatic test, or pictures of all its screens.
#   tools\test-creator.ps1                          the test, result in build\creator\test.txt
#   tools\test-creator.ps1 -Shots -Width 1280 -Height 720
#   tools\test-creator.ps1 -Sculpt                  only sculpting, with pictures of every drag
# Needs tools\build-character.ps1 and tools\build-character-studio.ps1 first. -Game <Hoamat.exe> runs a cooked build instead.
[CmdletBinding(PositionalBinding = $false)]
param([switch]$Shots, [switch]$Sculpt, [int]$Width = 1920, [int]$Height = 1080, [int]$TimeoutMinutes = 10, [string]$Engine = '', [string]$Game = '')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue 'render' $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
$out = "$root\build\creator"
New-Item -ItemType Directory -Force $out | Out-Null
if ($Shots) {
    $pictures = "$out\shots\${Width}x$Height"
    New-Item -ItemType Directory -Force $pictures | Out-Null
    $task = "-HoamatCreatorShots=`"$($pictures -replace '\\', '/')`""
    $log = "$out\shots.log"
} elseif ($Sculpt) {
    $pictures = "$out\sculpt"
    New-Item -ItemType Directory -Force $pictures | Out-Null
    $report = "$pictures\sculpt.txt"
    Remove-Item $report -ErrorAction SilentlyContinue
    $task = "-HoamatCreatorSculpt=`"$($pictures -replace '\\', '/')`""
    $log = "$out\sculpt.log"
} else {
    $report = "$out\test.txt"
    Remove-Item $report -ErrorAction SilentlyContinue
    $task = "-HoamatCreatorTest=`"$($report -replace '\\', '/')`""
    $log = "$out\test.log"
}
$arguments = @('/Game/Hoamat/Characters/Creator/L_CharacterCreator?game=/Script/HoamatCharacter.HoamatCreatorMode', '-RenderOffscreen', '-windowed', "-ResX=$Width", "-ResY=$Height",
    '-ForceRes', '-unattended', '-nosplash', '-nosound', $task, "-abslog=`"$log`"")
if ($Game) {
    $run = Start-Process $Game -PassThru -ArgumentList $arguments
} else {
    $run = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -PassThru -ArgumentList (@("`"$root\game\Hoamat.uproject`"") +
        $arguments[0] + '-game' + $arguments[1..($arguments.Count - 1)])
}
# without the handle the exit code is lost
$null = $run.Handle
if (-not $run.WaitForExit($TimeoutMinutes * 60000)) {
    Stop-Process -Id $run.Id -Force
    Get-Content $log -Tail 5
    throw "The creator did not end within $TimeoutMinutes minutes, see $log"
}
Select-String -Path $log -Pattern 'Creator:|CREATOR FAIL|LogTemp: Error|Fatal error|Assertion failed|Ensure condition' | ForEach-Object Line | Select-Object -First 40
if (-not $Shots) {
    if (-not (Test-Path $report)) { throw "No report, see $log" }
    Get-Content $report -Encoding UTF8
    exit $run.ExitCode
}
Get-ChildItem $pictures -Filter *.png | ForEach-Object FullName
