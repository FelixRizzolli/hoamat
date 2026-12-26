# Runs the tests of the people system without a window: data, plans of four weeks, a simulated week with 300
# invented persons, trouble, reactions and talks. Needs a built HoamatEditor target.
#   tools\test-people.ps1 [-Only Week]
# -Share 0.4 tries another part of the way that is planned in for the fast clock (FastClockShare).
# -Look also shows a village square in the game and takes screenshots into build\people-test.
param([string]$Engine = '', [string]$Only = '', [switch]$Look, [string]$Data = '', [string]$Share = '')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue $(if ($Look) { 'render' } else { 'test' }) $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
$out = "$root\build\people-test"
New-Item -ItemType Directory -Force $out | Out-Null
$python = Get-ChildItem "$Engine\Engine\Binaries\ThirdParty\Python3" -Recurse -Filter python.exe | Select-Object -First 1 -ExpandProperty FullName
$env:PYTHONDONTWRITEBYTECODE = 1
if (-not $Data) {
    $Data = "$out\data"
    & $python "$root\tools\people\make_test_people.py" $Data
    if ($LASTEXITCODE) { throw 'The test persons could not be made.' }
    & $python "$root\tools\people\validate_people.py" $Data | Select-Object -Last 1
    if ($LASTEXITCODE) { throw 'The test persons are not valid.' }
}
$folder = $Data -replace '\\', '/'
$game = "`"$root\game\Hoamat.uproject`""

if ($Look) {
    $log = "$out\look.log"
    $run = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -PassThru -ArgumentList @(
        $game, '/Engine/Maps/Entry?game=/Script/Engine.GameModeBase', '-game', '-RenderOffscreen', '-ResX=1600', '-ResY=900', '-ForceRes', '-unattended', '-nosplash', '-nosound', '-HoamatAlone',
        '-ini:Game:[/Script/HoamatPeople.HoamatPeopleSettings]:StartTime=2026.06.12-17.45.00,[/Script/HoamatPeople.HoamatPeopleSettings]:StandInClockSpeed=10',
        "-PeopleData=$folder", "-PeopleLook=`"$($out -replace '\\', '/')`"", "-abslog=`"$log`"")
}
else {
    $log = "$out\test.log"
    $run = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" -PassThru -ArgumentList @(
        $game, "`"-ExecCmds=Automation RunTests Hoamat.People.$Only; Quit`"", '-unattended', '-nopause', '-nosplash', '-nullrhi', '-nosound', '-HoamatAlone',
        '-TestExit="Automation Test Queue Empty"', "-PeopleData=$folder", $(if ($Share) { "-PeopleShare=$Share" } else { '-PeopleDefault' }), "-abslog=`"$log`"")
}
$run.PriorityClass = 'BelowNormal'
if (-not $run.WaitForExit(570000)) { $run.Kill(); throw "Stopped after 9 minutes, see $log" }
Select-String -Path $log -Pattern 'HOAMAT |Test Completed|LogAutomationController: Error|LogHoamatPeople: (Warning|Error)|Fatal error|Critical error|Assertion failed' |
    ForEach-Object { $_.Line -replace '^\[[^\]]*\]\[[^\]]*\]', '' }
if ($Look) {
    if (-not (Select-String -Path $log -Pattern 'HOAMAT look done' -Quiet)) { throw "The look did not finish, see $log" }
}
elseif ((Select-String -Path $log -Pattern 'Result=\{Fail' -Quiet) -or -not (Select-String -Path $log -Pattern 'Result=\{Success' -Quiet)) { throw "Tests failed, see $log" }
if (Select-String -Path $log -Pattern 'Fatal error|Critical error|Assertion failed' -Quiet) { throw "It crashed, see $log" }
