# Begins every job and story on the real map and plays it by moving the player from place to place. Says what is missing.
#   tools\test-all-jobs.ps1 [-Only apple_run,goats]
# The ways, the driving and the talks are not tested; for these see tools\test-jobs.ps1. Results in build\all-jobs.
param([string]$Only = '', [string]$People = '', [int]$Minutes = 9, [string]$Engine = '')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue 'test' $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
if (-not $People) { $People = "$root\game\Content\Hoamat\People\Data" }
if (-not (Test-Path "$People\places.json")) { throw "No places.json in $People, so the game has no jobs. Pass the data of the people with -People." }
$out = "$root\build\all-jobs"
New-Item -ItemType Directory -Force $out | Out-Null
$report = "$out\report.txt"
$log = "$out\test.log"
Remove-Item $report, "$out\*.png" -ErrorAction SilentlyContinue
$arguments = @("`"$root\game\Hoamat.uproject`"", '/Game/Hoamat/Maps/L_AuerMontan', '-game', '-unattended', '-nosplash', '-nosound', '-HoamatNoFade',
    "-PeopleData=`"$($People -replace '\\', '/')`"", "-HoamatAllJobs=`"$($report -replace '\\', '/')`"", "-abslog=`"$log`"")
$arguments += '-nullrhi', '-UseFixedTimeStep', '-FPS=20'
if ($Only) { $arguments += "-HoamatOnlyJobs=`"$Only`"" }
$game = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -PassThru -ArgumentList $arguments
$null = $game.Handle
$game.PriorityClass = 'BelowNormal'
if (-not $game.WaitForExit($Minutes * 60000)) { $game.Kill(); $null = $game.WaitForExit(5000); Write-Host "Stopped after $Minutes minutes, the list is not complete, see $log" }
if (-not (Test-Path $report)) { throw "No report, see $log" }
Get-Content $report -Encoding UTF8
Select-String $log -Pattern ': Error: |LogHoamat\w*: Warning|Fatal error|Assertion failed|Ensure condition' | Where-Object Line -NotLike '*LogAutomationTest: Error: Condition failed' | ForEach-Object Line | Select-Object -First 30
$unread = Select-String $log -Pattern ': Error: .*(Cannot read|cannot be read)'
if ($unread) { $unread | ForEach-Object Line }
if ($unread -or $game.ExitCode -ne 0 -or (Select-String $report -Pattern '^(FAIL|BROKEN)' -Quiet)) { exit 1 }
