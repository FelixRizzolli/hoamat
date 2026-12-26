# Tests of the fields, without a window: tiles around a viewer that stands, drives 1.3 km and jumps away; breaking, saving, seasons.
# -HoamatAlone: the tests bring their own neighbour, HoamatTogether would put its links in its place.
# Needs a built HoamatEditor target.
#   tools\test-fields.ps1 [-Only Stream|Break|Season]
param([string]$Engine = '', [string]$Only = '', [string]$Root = '')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue 'test' $PSCommandPath $PSBoundParameters
if (-not $Root) { $Root = Split-Path $PSScriptRoot }
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
$out = "$root\build\fields"
New-Item -ItemType Directory -Force $out | Out-Null
$log = "$out\test.log"
$run = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" -PassThru -ArgumentList @(
    "`"$root\game\Hoamat.uproject`"", "`"-ExecCmds=Automation RunTests Hoamat.Fields.$Only; Quit`"", '-unattended', '-nopause', '-nosplash', '-nullrhi', '-nosound', '-multiprocess', '-HoamatAlone',
    '-TestExit="Automation Test Queue Empty"', "-abslog=`"$log`"")
$run.PriorityClass = 'BelowNormal'
if (-not $run.WaitForExit(560000)) { $run.Kill(); throw "Stopped after nine minutes, see $log" }
Select-String -Path $log -Pattern 'HOAMAT |Test Completed|LogAutomationController: Error|LogHoamatFields: (Warning|Error)|Fatal error|Assertion|Ensure' |
    ForEach-Object { $_.Line -replace '^\[[^\]]*\]\[[^\]]*\]', '' }
if ((Select-String -Path $log -Pattern 'Result=\{Fail' -Quiet) -or -not (Select-String -Path $log -Pattern 'Result=\{Success' -Quiet)) { throw "Tests failed, see $log" }
# also when all tests were through already
if (Select-String -Path $log -Pattern 'Fatal error|Critical error|Assertion failed' -Quiet) { throw "It crashed, see $log" }
