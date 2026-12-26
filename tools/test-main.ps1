# The gate after every merge: starts the game of this commit as a player does (title, new game, real map, no data passed by
# hand), looks whether every module is alive, and saves. Fails on a check, and on every warning or error of our own modules
# that is not in tools\main-known.txt.
#   tools\test-main.ps1
# Needs a clean worktree, a built HoamatEditor target and the LFS files. Results in build\main-test.
param([int]$Minutes = 4, [string]$Engine = '')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue 'render' $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
# what is only on this disk would hide that it is missing in the commit
$changed = @(git -C $root status --porcelain)
if ($LASTEXITCODE -ne 0) { throw 'git status does not work here.' }
if ($changed) { throw "The worktree is not clean, so this would not test the commit:`n$($changed -join "`n")" }
"commit $(git -C $root log -1 --format='%h %s')"
if (-not (Test-Path "$root\game\Content\Characters\Mannequins\Meshes\SKM_Manny_Simple.uasset")) { & "$PSScriptRoot\get-mannequin.ps1" -Engine $Engine }
$out = "$root\build\main-test"
New-Item -ItemType Directory -Force $out | Out-Null
$report = "$out\report.txt"
$log = "$out\test.log"
Remove-Item $report, $log -ErrorAction SilentlyContinue
$game = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -PassThru -ArgumentList @("`"$root\game\Hoamat.uproject`"", '-game', '-unattended', '-nosplash',
    '-DeterministicAudio', '-RenderOffscreen', '-windowed', '-ResX=1280', '-ResY=720', "-HoamatMainTest=`"$($report -replace '\\', '/')`"", "-abslog=`"$log`"")
$null = $game.Handle
$game.PriorityClass = 'BelowNormal'
if (-not $game.WaitForExit($Minutes * 60000)) { $game.Kill(); throw "Stopped after $Minutes minutes, see $log" }
if (-not (Test-Path $report)) { throw "No report, see $log" }
Get-Content $report -Encoding UTF8
$known = @(Get-Content "$PSScriptRoot\main-known.txt" -Encoding UTF8 | Where-Object { $_ -and $_ -notlike '#*' } | ForEach-Object { ($_ -split ' # ')[0] })
$bad = @(Select-String $log -Pattern '(LogHoamat\w*|LogTemp): (Warning|Error): |Fatal error|Assertion failed|Ensure condition failed' | ForEach-Object { $_.Line -replace '^\[[^\]]*\]\[[^\]]*\]', '' } |
    Where-Object { $line = $_; -not ($known | Where-Object { $line -match $_ }) } | Group-Object | Sort-Object Count -Descending)
if ($bad) { "$($bad.Count) different warnings and errors of our modules:"; $bad | Select-Object -First 30 | ForEach-Object { "  $($_.Count) x $($_.Name)" } }
if ($bad -or $game.ExitCode -ne 0 -or (Select-String $report -Pattern '^FAIL' -Quiet)) { "RED"; exit 1 }
"GREEN"
