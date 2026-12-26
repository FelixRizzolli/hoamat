# Makes the ground of the fields (Content/Hoamat/Fields) and puts it into the terrain materials. Needs a built HoamatEditor target and a graphics card.
#   tools\make-field-ground.ps1
param([string]$Engine = '')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue 'import' $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
$out = "$root\build\fields"
New-Item -ItemType Directory -Force $out | Out-Null
$log = "$out\materials.log"
$run = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" -PassThru -ArgumentList @("`"$root\game\Hoamat.uproject`"", '-run=pythonscript', "`"-script=$($root -replace '\\', '/')/game/Content/Python/field_ground.py`"",
    '-unattended', '-nopause', '-nosplash', '-AllowCommandletRendering', '-nosound', '-multiprocess', "-abslog=`"$log`"")
$run.PriorityClass = 'BelowNormal'
if (-not $run.WaitForExit(200000)) { $run.Kill(); throw "Stopped, it took too long, see $log" }
Select-String -Path $log -Pattern 'HOAMAT |LogPython: Error|Fatal error|Failed to compile' | ForEach-Object { $_.Line -replace '^\[[^\]]*\]\[[^\]]*\]', '' }
if ((Select-String -Path $log -Pattern 'HOAMAT fields done').Count -lt 1) { throw "Not all materials were made, see $log" }
