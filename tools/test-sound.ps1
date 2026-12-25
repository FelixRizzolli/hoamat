# Tests the generated sounds without a window and without a sound card.
#   tools\test-sound.ps1 [-Only Engines|Road|Short|Lasting|Rules|Data|RadioRules|RadioMusic|Live]
# Writes every sound as a wav file to build\sound-test: listen to them, numbers cannot judge a sound.
# Needs a built HoamatEditor target.
param([string]$Engine = '', [string]$Only = '', [int]$Minutes = 10)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue 'test' $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
$out = "$root\build\sound-test"
New-Item -ItemType Directory -Force $out | Out-Null
$log = "$out\test.log"
$tests = if ($Only) { "Hoamat.Sound.$Only" } else { 'Hoamat.Sound' }
# -DeterministicAudio renders the sound in step with the game instead of the sound card. It makes 1/30 s of
# sound per frame, whatever the frame rate is, so the game has to run with 30 frames
$run = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" -PassThru -WindowStyle Hidden -ArgumentList @(
    "`"$root\game\Hoamat.uproject`"", '/Engine/Maps/Entry?game=/Script/Engine.GameModeBase', '-game', "-ExecCmds=`"Automation RunTests $tests;Quit`"",
    '-nullrhi', '-DeterministicAudio', '-unattended', '-nosplash', '-nopause', '-UseFixedTimeStep', '-FPS=30', '-HoamatAlone', "-abslog=`"$log`"")
$null = $run.Handle
try { $run.PriorityClass = 'BelowNormal' } catch { }
if (-not $run.WaitForExit($Minutes * 60000)) { $run.Kill(); throw "Test took longer than $Minutes minutes, see $log" }
Select-String -Path $log -Pattern 'LogAutomationController: |: Error: |Assertion failed|Fatal error' | ForEach-Object { $_.Line -replace '^\[[^\]]*\]\[[^\]]*\]', '' }
if (-not (Select-String -Path $log -Pattern 'Test Completed. Result=\{Success\}' -Quiet)) { throw "No test succeeded, see $log" }
if (Select-String -Path $log -Pattern 'Test Completed. Result=\{Fail' -Quiet) { Write-Host "Tests failed, see $log"; exit 1 }
# also after the last test, when the game quits
if (Select-String -Path $log -Pattern 'Fatal error|Critical error|Assertion failed' -Quiet) { Write-Host "Crashed, see $log"; exit 1 }
