# Imports the model of an animal with its motions and textures into game\Content\Hoamat\AnimalModels.
#   tools\import-animals.ps1 -Models <folder with cow.glb, cow_mid.glb, cow_far.glb> -Textures <folder with info.json and T_cow_*.png> [-Name Cow]
# Needs a built HoamatEditor target. The values for the game ("model" in models.json) come from info.json.
param([Parameter(Mandatory)][string]$Models, [Parameter(Mandatory)][string]$Textures, [string]$Name = 'Cow', [string]$Engine = '')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
$env:HOAMAT_ANIMAL_MODELS = (Resolve-Path $Models).Path -replace '\\', '/'
$env:HOAMAT_ANIMAL_TEXTURES = (Resolve-Path $Textures).Path -replace '\\', '/'
$env:HOAMAT_ANIMAL = $Name
$log = "$root\build\animals\import.log"
New-Item -ItemType Directory -Force (Split-Path $log) | Out-Null
$run = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -PassThru -ArgumentList @(
    "`"$root\game\Hoamat.uproject`"", '/Engine/Maps/Templates/Template_Default', '-ExecCmds="py import_animals.py"', '-RenderOffscreen', '-unattended', '-nosplash', '-nosound', '-multiprocess', "-abslog=`"$log`"")
$run.PriorityClass = 'BelowNormal'
if (-not $run.WaitForExit(540000)) { $run.Kill(); throw "Stopped after 9 minutes, see $log" }
Select-String -Path $log -Pattern 'HOAMAT |LogPython: Error|LogInterchange.*: (Error|Warning)|LogMaterial: Error|Fatal error' | ForEach-Object { $_.Line -replace '^\[[^\]]*\]\[[^\]]*\]', '' }
if (-not (Select-String -Path $log -Pattern 'HOAMAT done' -Quiet)) { throw "Import failed, see $log" }
