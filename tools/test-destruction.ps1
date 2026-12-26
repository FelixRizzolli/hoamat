# Tests of everything that breaks, without a window: a tractor through 20 rows of vines, a village, meshes of a map.
# Needs a built HoamatEditor target.
#   tools\test-destruction.ps1 [-Only Tractor|Village|MapMeshes]
param([string]$Engine = '', [string]$Only = '')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue 'test' $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
$out = "$root\build\destruction"
New-Item -ItemType Directory -Force $out | Out-Null
$log = "$out\test.log"
$run = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" -PassThru -ArgumentList @(
    "`"$root\game\Hoamat.uproject`"", "`"-ExecCmds=Automation RunTests Hoamat.Destruction.$Only; Quit`"", '-unattended', '-nopause', '-nosplash', '-nullrhi', '-nosound', '-multiprocess', '-HoamatAlone',
    '-TestExit="Automation Test Queue Empty"', "-abslog=`"$log`"")
$run.PriorityClass = 'BelowNormal'
if (-not $run.WaitForExit(560000)) { $run.Kill(); throw "Stopped after nine minutes, see $log" }
Select-String -Path $log -Pattern 'HOAMAT |Test Completed|LogAutomationController: Error|LogHoamatDestruction: (Warning|Error)|Fatal error|Assertion|Ensure' |
    ForEach-Object { $_.Line -replace '^\[[^\]]*\]\[[^\]]*\]', '' }
if (Select-String -Path $log -Pattern 'Fatal error|Critical error|Assertion failed' -Quiet) { throw "Unreal crashed, see $log" }
if ((Select-String -Path $log -Pattern 'Result=\{Fail' -Quiet) -or -not (Select-String -Path $log -Pattern 'Result=\{Success' -Quiet)) { throw "Tests failed, see $log" }
