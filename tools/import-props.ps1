# Imports the roadside props of a built area into its map. Close the Unreal editor first.
#   .venv\Scripts\python pipeline\build_props.py
#   tools\import-props.ps1 auer-montan          (add -Night to import with the street lamps on)
# -Only tiles.json places only the tiles of that list again, for example ["05_46"].
param([string]$Area = 'auer-montan', [string]$Only = '', [string]$Engine = '', [switch]$Night)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue 'import' $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot

# The folder of Unreal Engine 5.9: registry, then the Epic launcher's list, then the usual places.
function Find-Engine {
    $found = @(
        (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
        (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory
    )
    $list = "$env:ProgramData\Epic\UnrealEngineLauncher\LauncherInstalled.dat"
    if (Test-Path $list) {
        $found += ((Get-Content $list -Raw | ConvertFrom-Json).InstallationList | Where-Object AppName -eq 'UE_5.9').InstallLocation
    }
    $found += "$env:ProgramFiles\Epic Games\UE_5.9", "$env:USERPROFILE\Epic Games\UE_5.9"
    $found | Where-Object { $_ -and (Test-Path "$_\Engine\Binaries\Win64\UnrealEditor.exe") } | Select-Object -First 1
}

if (-not $Engine) { $Engine = Find-Engine }
if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
Write-Host "Engine: $Engine"
$source = "$root\build\$Area\props"
if (-not (Test-Path "$source\placement.json")) { throw "$source is missing. Run pipeline\build_props.py first." }
$env:HOAMAT_PROPS = $source -replace '\\', '/'
$env:HOAMAT_NIGHT = if ($Night) { '1' } else { '0' }
$env:HOAMAT_ONLY = if ($Only) { (Resolve-Path $Only).Path -replace '\\', '/' } else { '' }
$log = "$source\import.log"
Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -Wait -ArgumentList @(
    "`"$root\game\Hoamat.uproject`"", '/Engine/Maps/Templates/Template_Default', '-ExecCmds="py import_props.py"', '-RenderOffscreen', '-unattended', '-nosplash', "-abslog=`"$log`"")
Select-String -Path $log -Pattern 'HOAMAT |LogPython: Error' | ForEach-Object Line
if (-not (Select-String -Path $log -Pattern 'HOAMAT done' -Quiet)) { throw "Import failed, see $log" }
