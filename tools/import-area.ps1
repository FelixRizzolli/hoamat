# Imports a built area into the Unreal project. Close the Unreal editor first.
#   tools\import-area.ps1 auer-montan
# -Only names.json imports only the meshes named in that list. Terrain and places are always compared with the whole area.
param([string]$Area = 'auer-montan', [string]$Only = '', [string]$Engine = '')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue 'import' $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
$source = "$root\build\$Area"
if (-not (Test-Path "$source\area.json")) { throw "$source is missing. Run pipeline\build_area.py first." }
$env:HOAMAT_AREA = $source -replace '\\', '/'
$env:HOAMAT_ONLY = if ($Only) { (Resolve-Path $Only).Path -replace '\\', '/' } else { '' }
$log = "$source\import.log"
$editor = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -PassThru -Wait -ArgumentList @(
    "`"$root\game\Hoamat.uproject`"", '/Engine/Maps/Templates/Template_Default', '-ExecCmds="py import_area.py"', '-RenderOffscreen', '-unattended', '-nosplash', "-abslog=`"$log`"")
Select-String -Path $log -Pattern 'HOAMAT |LogPython: Error' | ForEach-Object Line
if (-not (Select-String -Path $log -Pattern 'HOAMAT done' -Quiet)) { throw "Import failed, see $log" }
