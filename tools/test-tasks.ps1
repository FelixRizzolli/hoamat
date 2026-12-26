# Runs the tests of tasks, money, police and repairs without a window. A simulated player goes through every job
# and story in every way: kind, mischief, all mistakes, saved and loaded, nobody there. Needs a built HoamatEditor target.
#   tools\test-tasks.ps1 [-Only Played] [-People <folder with places.json, hooks.json and dialogues_stories.json>] [-Roads distances.json]
param([string]$Engine = '', [string]$Only = '', [string]$People = '', [string]$Roads = '')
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
if (-not (Test-Path "$People\places.json")) { throw "No places.json in $People. Pass the data of the people with -People." }
if (-not $Roads -and (Test-Path "$root\tools\tasks\distances.json")) { $Roads = "$root\tools\tasks\distances.json" }
$out = "$root\build\tasks-test"
New-Item -ItemType Directory -Force $out | Out-Null
$log = "$out\test.log"
$run = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" -PassThru -ArgumentList @(
    "`"$root\game\Hoamat.uproject`"", "`"-ExecCmds=Automation RunTests Hoamat.Tasks.$Only; Quit`"", '-unattended', '-nopause', '-nosplash', '-nullrhi', '-nosound', '-multiprocess',
    '-TestExit="Automation Test Queue Empty"', "-PeopleData=`"$($People -replace '\\', '/')`"", "-TasksRoads=`"$($Roads -replace '\\', '/')`"", "-abslog=`"$log`"")
$run.PriorityClass = 'BelowNormal'
if (-not $run.WaitForExit(570000)) { $run.Kill(); throw "Stopped after 9 minutes, see $log" }
Select-String -Path $log -Pattern 'HOAMAT |Test Completed|LogAutomationController: Error|LogHoamatTasks: (Warning|Error)|Fatal error|Assertion|Ensure' |
    ForEach-Object { $_.Line -replace '^\[[^\]]*\]\[[^\]]*\]', '' }
if ((Select-String -Path $log -Pattern 'Result=\{Fail' -Quiet) -or -not (Select-String -Path $log -Pattern 'Result=\{Success' -Quiet)) { throw "Tests failed, see $log" }
