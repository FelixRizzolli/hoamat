# Tests the traffic without a window: an hour at several places, the same seed twice, panic, closed roads, buses and a fire engine.
#   tools\test-traffic.ps1 [-Only Hour|SameSeed|Chaos|LongVehicles]
# Needs a built HoamatEditor target.
param([string]$Engine = '', [string]$Only = '')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
$out = "$root\build\traffic-test"
New-Item -ItemType Directory -Force $out | Out-Null
$log = "$out\test.log"
$tests = if ($Only) { "Hoamat.Traffic.$Only" } else { 'Hoamat.Traffic' }
$run = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" -PassThru -NoNewWindow -ArgumentList @(
    "`"$root\game\Hoamat.uproject`"", '/Engine/Maps/Entry', "-ExecCmds=`"Automation RunTests $tests;Quit`"",
    '-TestExit="Automation Test Queue Empty"', '-nullrhi', '-unattended', '-nosplash', '-nosound', '-HoamatAlone', "-abslog=`"$log`"") -RedirectStandardOutput "$out\console.txt"
$run.PriorityClass = 'BelowNormal'
if (-not $run.WaitForExit(540000)) { $run.Kill(); throw "Longer than nine minutes, stopped. See $log" }
$lines = Select-String -Path $log -Pattern 'HOAMAT |Test Completed|LogAutomationController: Error|Fatal error|Critical error|Assertion failed' | ForEach-Object Line
$lines
if (-not ($lines -match 'Test Completed')) { throw "No test ran, see $log" }
if ($lines -match 'Result=\{Fail|Fatal error|Critical error|Assertion failed') { Write-Host "Checks failed, see $log"; exit 1 }
