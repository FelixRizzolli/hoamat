# Generates the vehicle meshes and imports them with their data into the Unreal project.
#   tools\import-vehicles.ps1
# Needs the .venv of the map pipeline and a built HoamatEditor target.
param([string]$Engine = '', [string]$Python = '')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue 'import' $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
if (-not $Python) { $Python = "$root\.venv\Scripts\python.exe" }
$source = "$root\build\vehicles"
& $Python "$root\tools\vehicles\models.py" $source
if ($LASTEXITCODE) { throw 'Model generation failed.' }
$env:HOAMAT_VEHICLES = $source -replace '\\', '/'
$log = "$source\import.log"
Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -Wait -ArgumentList @(
    "`"$root\game\Hoamat.uproject`"", '/Engine/Maps/Templates/Template_Default', '-ExecCmds="py import_vehicles.py"', '-RenderOffscreen', '-unattended', '-nosplash', "-abslog=`"$log`"")
Select-String -Path $log -Pattern 'HOAMAT |LogPython: Error' | ForEach-Object Line
if (-not (Select-String -Path $log -Pattern 'HOAMAT done' -Quiet)) { throw "Import failed, see $log" }
