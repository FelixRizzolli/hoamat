# Imports the sky: noise, moon, far mountains, rain and all sky materials. Close the Unreal editor first.
#   python pipeline\build_sky.py      makes build\sky
#   tools\import-sky.ps1                     everything; or one of the parts: assets, materials, copies
param([string]$Engine = '', [string]$Parts = 'assets materials copies', [int]$Minutes = 40)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue 'import' $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
$source = "$root\build\sky"
if (-not (Test-Path "$source\stars.json")) { throw "$source is missing. Run pipeline\build_sky.py first." }
# -multiprocess: do not wait for a compile that runs in another folder
$env:HOAMAT_SKY_PARTS = $Parts
$env:HOAMAT_SKY = $source -replace '\\', '/'
$log = "$source\import.log"
$editor = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -PassThru -ArgumentList @(
    "`"$root\game\Hoamat.uproject`"", '/Engine/Maps/Templates/Template_Default', '-ExecCmds="py import_sky.py"', '-RenderOffscreen', '-unattended', '-nosplash', '-nosound', '-multiprocess', "-abslog=`"$log`"")
$editor.PriorityClass = 'BelowNormal'
if (-not $editor.WaitForExit($Minutes * 60000)) { $editor.Kill(); throw "Import took longer than $Minutes minutes, see $log" }
Select-String -Path $log -Pattern 'HOAMAT |LogPython: Error|Failed to compile Material|error X|\.usf.*error' | Select-Object -First 80 | ForEach-Object Line
if (-not (Select-String -Path $log -Pattern 'HOAMAT done' -Quiet)) { throw "Import failed, see $log" }
if (Select-String -Path $log -Pattern 'Failed to compile Material .*(M_Sky|MF_Sky)|Sky/Generated/.*Failed to compile Material' -Quiet) { throw "A material did not compile, see $log" }
