# Runs the character test level in the game, takes pictures and measures frame time and memory.
#   tools\test-character.ps1            all pictures and the report
#   tools\test-character.ps1 pose_      only pictures whose name starts like this
# Results: build\character\shots
# -Game <Hoamat.exe> runs a cooked build instead; its level and Test/Generated have to be cooked.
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
$out = "$root\build\character\shots"
New-Item -ItemType Directory -Force $out | Out-Null
$list = "$root\build\character\shots.json"
if ($Only.Count -eq 1 -and (Test-Path $Only[0])) {
    # a hand written picture list
    $list = (Resolve-Path $Only[0]).Path
} else {
    & $Python "$root\tools\character_shots.py" $out $list @Only
    if ($LASTEXITCODE) { throw 'Cannot write the picture list.' }
}
$log = "$root\build\character\shots.log"
$arguments = @('-RenderOffscreen', '-windowed', '-ResX=1600', '-ResY=900', '-unattended', '-nosplash', '-nosound',
    "-HoamatShots=`"$($list -replace '\\', '/')`"", "-abslog=`"$log`"")
if ($Extra) { $arguments += $Extra }
if ($Game) {
    # a cooked build
    Start-Process $Game -Wait -ArgumentList (@('/Game/Hoamat/Characters/Test/L_CharacterTest') + $arguments)
} else {
    Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -Wait -ArgumentList (@("`"$root\game\Hoamat.uproject`"",
        '/Game/Hoamat/Characters/Test/L_CharacterTest', '-game') + $arguments)
}
Select-String -Path $log -Pattern 'LogTemp|Error:|Fatal error|Assertion failed' | ForEach-Object Line | Select-Object -First 40
if (Test-Path "$out\report.txt") { Get-Content "$out\report.txt" }
