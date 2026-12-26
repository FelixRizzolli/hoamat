# Does a job from start to end on the real map with the real person, keys and tractor: load, get in, deliver, paid.
#   tools\test-jobs.ps1 [-Look] [-Lending] [-Place 2] [-People <folder with the data of the people>]
# The jobs need the places and persons of HoamatPeople. While that module is not there, -People says where they are.
# -Lending drives nothing: it looks for a place for the vehicle of every job and fails where there is no good one.
# -Place 3 acts as if the two best places for the lent tractor were occupied, as the traffic does it now and then; the log names them.
# Without a window; -Look renders and takes a picture of each step. Results in build\job-test (with -Look in build\job-test\look).
# Needs a built HoamatEditor target, the mannequin (tools\get-mannequin.ps1) and the LFS files of the map and the vehicles.
param([switch]$Look, [switch]$Lending, [int]$Place = 1, [string]$People = '', [int]$Minutes = 8, [string]$Engine = '')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue $(if ($Look) { 'render' } else { 'test' }) $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
if (-not $People) { $People = "$root\game\Content\Hoamat\People\Data" }
if (-not (Test-Path "$People\places.json")) { throw "No places.json in $People, so the game has no jobs. Pass the data of the people with -People." }
$out = "$root\build\job-test$(if ($Look) { '\look' } elseif ($Lending) { '\lending' })"
New-Item -ItemType Directory -Force $out | Out-Null
$report = "$out\report.txt"
$log = "$out\test.log"
Remove-Item $report, "$out\*.png" -ErrorAction SilentlyContinue
$arguments = @("`"$root\game\Hoamat.uproject`"", '/Game/Hoamat/Maps/L_AuerMontan', '-game', '-unattended', '-nosplash', '-nosound',
    "-PeopleData=`"$($People -replace '\\', '/')`"", "-HoamatJobTest=`"$($report -replace '\\', '/')`"", "-abslog=`"$log`"")
if ($Lending) { $arguments += '-HoamatLending' }
if ($Place -gt 1) { $arguments += "-HoamatLendPlace=$Place" }
if ($Look) { $arguments += '-RenderOffscreen', '-windowed', '-ResX=1280', '-ResY=720' } else { $arguments += '-nullrhi', '-UseFixedTimeStep', '-FPS=30' }
$game = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -PassThru -ArgumentList $arguments
$null = $game.Handle
$game.PriorityClass = 'BelowNormal'
if (-not $game.WaitForExit($Minutes * 60000)) { $game.Kill(); throw "Stopped after $Minutes minutes, see $log" }
if (-not (Test-Path $report)) { throw "No report, see $log" }
Get-Content $report -Encoding UTF8
Select-String $log -Pattern ': Error: |LogHoamat\w*: Warning|Fatal error|Assertion failed|Ensure condition' | Where-Object Line -NotLike '*LogAutomationTest: Error: Condition failed' | ForEach-Object Line | Select-Object -First 30
$unread = Select-String $log -Pattern ': Error: .*(Cannot read|cannot be read)'
if ($unread) { $unread | ForEach-Object Line }
if ($unread -or $game.ExitCode -ne 0 -or (Select-String $report -Pattern '^FAIL' -Quiet)) { exit 1 }
