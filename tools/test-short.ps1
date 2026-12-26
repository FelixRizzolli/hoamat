# The short test before a commit is handed in: one start of the game with traffic, people and animals. Talks to a person,
# takes his job, gets into the lent tractor, drives 200 m, gets out, saves, breaks a lamp, loads, and looks whether all is as saved.
#   tools\test-short.ps1
# Without a window. It does not replace the tests of your own module. Results in build\short-test.
# Needs a built HoamatEditor target, the mannequin (tools\get-mannequin.ps1) and the LFS files of the map and the vehicles.
param([int]$Minutes = 5, [string]$Engine = '')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue 'test' $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
"commit $(git -C $root log -1 --format='%h %s')"
$changed = @(git -C $root status --porcelain)
if ($changed) { "NOT CLEAN: $($changed.Count) files are not committed" }
$out = "$root\build\short-test"
New-Item -ItemType Directory -Force $out | Out-Null
$report = "$out\report.txt"
$log = "$out\test.log"
Remove-Item $report, $log -ErrorAction SilentlyContinue
# -Multiprocess: otherwise the start waits as long as any build runs
$game = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -PassThru -ArgumentList @("`"$root\game\Hoamat.uproject`"", '/Game/Hoamat/Maps/L_AuerMontan',
    '-game', '-unattended', '-nosplash', '-nosound', '-nullrhi', '-UseFixedTimeStep', '-FPS=30', '-Multiprocess', '-HoamatShort',
    "-PeopleData=`"$("$root\game\Content\Hoamat\People\Data" -replace '\\', '/')`"", "-HoamatJobTest=`"$($report -replace '\\', '/')`"", "-abslog=`"$log`"")
$null = $game.Handle
$game.PriorityClass = 'BelowNormal'
if (-not $game.WaitForExit($Minutes * 60000)) { $game.Kill(); throw "Stopped after $Minutes minutes, see $log" }
if (-not (Test-Path $report)) { throw "No report, see $log" }
Get-Content $report -Encoding UTF8
# a build from before this test runs the long one instead
$short = Select-String $report -Pattern 'the lamp stands again' -Quiet
if (-not $short) { "The end of the short test is missing: it stopped before, or the game is not built from this commit" }
Select-String $log -Pattern 'LogHoamat\w*: (Warning|Error)|Fatal error|Assertion failed|Ensure condition' | ForEach-Object Line | Select-Object -First 30
if (-not $short -or $game.ExitCode -ne 0 -or (Select-String $report -Pattern '^FAIL' -Quiet) -or (Select-String $log -Pattern 'Fatal error|Assertion failed' -Quiet)) { "RED"; exit 1 }
"GREEN"
