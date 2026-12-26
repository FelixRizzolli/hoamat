# Generates the vehicle meshes and imports them with their data into the Unreal project.
#   tools\import-vehicles.ps1 [-Only Golf,Ape] [-Materials] [-DataOnly]
# -Only imports the meshes of these vehicles, the others and the shared materials stay as they are.
# -Materials makes the shared materials anew too.
# -KeepNormals leaves mirrors and flat panels as they are in the model.
# -DataOnly writes only the numbers and colours of vehicles.json and surfaces.json, meshes and shared materials stay.
# Needs the .venv of the map pipeline and a built HoamatEditor target.
param([string]$Engine = '', [string]$Python = '', [string]$Only = '', [switch]$Materials, [switch]$DataOnly, [switch]$KeepNormals, [int]$Minutes = 60)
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
if (-not $DataOnly) {
    & $Python "$root\tools\vehicles\models.py" $source ($Only -replace ' ', '')
    if ($LASTEXITCODE) { throw 'Model generation failed.' }
    & $Python "$root\tools\vehicles\digits.py" "$source\T_VehicleDigits.png"
    if ($LASTEXITCODE) { throw 'The figures of the instruments could not be drawn.' }
    if (Test-Path "$source\corrected") { Remove-Item "$source\corrected" -Recurse }
    if (-not $KeepNormals) { & $Python "$root\tools\vehicles\normals.py" "$source\corrected" ($Only -replace ' ', '') }
    if ($LASTEXITCODE) { throw 'Correction of the normals failed.' }
    & $Python "$root\tools\vehicles\detail.py" ($Only -replace ' ', '')
    if ($LASTEXITCODE) { throw 'Fine parts of a model would be lost.' }
}
New-Item -ItemType Directory -Force $source | Out-Null
$env:HOAMAT_ONLY = $Only -replace ' ', ''
$env:HOAMAT_MATERIALS = if ($Materials) { '1' } else { '' }
$env:HOAMAT_DATA_ONLY = if ($DataOnly) { '1' } else { '' }
# The game loads the catalog at the start of the editor, and then the materials cannot be made again. The import writes it
# anew; the old one waits outside and comes back if that fails.
$catalog = "$root\game\Content\Hoamat\Vehicles\DA_VehicleCatalog.uasset"
$kept = "$source\DA_VehicleCatalog.old"
if (-not $DataOnly -and ($Materials -or -not $Only) -and (Test-Path $catalog)) { Move-Item $catalog $kept -Force }
$env:HOAMAT_VEHICLES = $source -replace '\\', '/'
$log = "$source\import.log"
$editor = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -PassThru -ArgumentList @(
    "`"$root\game\Hoamat.uproject`"", '/Engine/Maps/Templates/Template_Default', '-ExecCmds="py import_vehicles.py"', '-RenderOffscreen', '-unattended', '-nosplash', "-abslog=`"$log`"")
# not -Wait, which also waits for helper programs the editor leaves running
if (-not $editor.WaitForExit($Minutes * 60000)) { Stop-Process -Id $editor.Id -Force; Write-Host "Stopped after $Minutes minutes" }
if (Test-Path $kept) { if (Test-Path $catalog) { Remove-Item $kept } else { Move-Item $kept $catalog } }
Select-String -Path $log -Pattern 'HOAMAT |LogPython: Error' | ForEach-Object Line
if (-not (Select-String -Path $log -Pattern 'HOAMAT done' -Quiet)) { throw "Import failed, see $log" }
$broken = Select-String -Path $log -Pattern 'Failed to compile Material' | ForEach-Object Line
if ($broken) { $broken; throw 'A material does not compile and would be drawn grey.' }
