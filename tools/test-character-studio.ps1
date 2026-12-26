# Runs the character creator level in the game, takes pictures and measures GPU time at 1920 x 1080.
#   tools\test-character-studio.ps1              all pictures and measurements
#   tools\test-character-studio.ps1 man_soft_    only shots whose name starts like this
# Results: build\studio\shots
# -Game <Hoamat.exe> runs a cooked build instead.
[CmdletBinding(PositionalBinding = $false)]
param([string]$Engine = '', [string]$Python = '', [string]$Game = '', [string]$Extra = '', [Parameter(ValueFromRemainingArguments)][string[]]$Only)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue 'render' $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
if (-not $Python) {
    # a worktree uses the Python of the main checkout
    $main = Split-Path (git -C $root rev-parse --path-format=absolute --git-common-dir)
    $Python = @("$root\.venv\Scripts\python.exe", "$main\.venv\Scripts\python.exe") | Where-Object { Test-Path $_ } | Select-Object -First 1
    if (-not $Python) { throw 'No Python found, pass one with numpy and pillow with -Python.' }
}
$out = "$root\build\studio\shots"
New-Item -ItemType Directory -Force $out | Out-Null
Remove-Item "$out\studio_report.txt" -ErrorAction SilentlyContinue
$list = "$root\build\studio\shots.json"
if ($Only.Count -eq 1 -and (Test-Path $Only[0])) {
    $list = (Resolve-Path $Only[0]).Path
} else {
    & $Python "$root\tools\studio\shots.py" $out $list @Only
    if ($LASTEXITCODE) { throw 'Cannot write the picture list.' }
}
$log = "$root\build\studio\shots.log"
$arguments = @('-RenderOffscreen', '-windowed', '-ResX=1920', '-ResY=1080', '-ForceRes', '-unattended', '-nosplash', '-nosound',
    "-HoamatStudioShots=`"$($list -replace '\\', '/')`"", "-abslog=`"$log`"")
if ($Extra) { $arguments += $Extra }
$level = '/Game/Hoamat/Characters/Creator/L_CharacterCreator?game=/Script/HoamatCharacter.HoamatCreatorTestMode'
if ($Game) {
    Start-Process $Game -Wait -ArgumentList (@($level) + $arguments)
} else {
    Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -Wait -ArgumentList (@("`"$root\game\Hoamat.uproject`"", $level, '-game') + $arguments)
}
Select-String -Path $log -Pattern 'LogTemp|Error:|Fatal error|Assertion failed' | ForEach-Object Line | Select-Object -First 40
if (Test-Path "$out\studio_report.txt") { Get-Content "$out\studio_report.txt" }
