# Tests of the animals. Needs a built HoamatEditor target.
#   tools\test-animals.ps1 [-Only Scenes|World|Model|Cost]     without a window
#   tools\test-animals.ps1 -Look [-Only cow]                         pictures of real herds on L_AuerMontan, in build\animals
[CmdletBinding(PositionalBinding = $false)]
param([string]$Only = '', [switch]$Look, [string]$Engine = '')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue $(if ($Look) { 'render' } else { 'test' }) $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
$out = "$root\build\animals"
New-Item -ItemType Directory -Force $out | Out-Null
$log = "$out\$(if ($Look) { 'look' } else { 'test' }).log"
$arguments = @("`"$root\game\Hoamat.uproject`"")
if ($Look) {
    Remove-Item "$out\$(if ($Only) { "$Only*" } else { '*' }).png" -ErrorAction SilentlyContinue
    $arguments += '/Game/Hoamat/Maps/L_AuerMontan', '-game', '-HoamatAnimalsBoth', '-RenderOffscreen', '-ResX=1280', '-ResY=720', "-HoamatAnimalsLook=`"$($out -replace '\\', '/')`""
    if ($Only) { $arguments += "-HoamatAnimalsOnly=$Only" }
} else {
    $arguments += "`"-ExecCmds=Automation RunTests Hoamat.Animals.$Only; Quit`"", '-nullrhi', '-TestExit="Automation Test Queue Empty"'
}
$arguments += '-unattended', '-nopause', '-nosplash', '-nosound', '-multiprocess', "-abslog=`"$log`""
$exe = if ($Look) { 'UnrealEditor.exe' } else { 'UnrealEditor-Cmd.exe' }
$run = Start-Process "$Engine\Engine\Binaries\Win64\$exe" -PassThru -ArgumentList $arguments
$run.PriorityClass = 'BelowNormal'
$slow = -not $run.WaitForExit(540000)
if ($slow) { $run.Kill() }
Select-String -Path $log -Pattern 'HOAMAT |Test Completed|LogAutomationController: Error|LogHoamatAnimals|Fatal error|Assertion|Ensure|could not be found' |
    ForEach-Object { $_.Line -replace '^\[[^\]]*\]\[[^\]]*\]', '' }
if ($slow) { throw "Stopped after 9 minutes, see $log" }
if (-not $Look -and ((Select-String -Path $log -Pattern 'Result=\{Fail' -Quiet) -or -not (Select-String -Path $log -Pattern 'Result=\{Success' -Quiet))) { throw "Tests failed, see $log" }
