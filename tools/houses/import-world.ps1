# Puts buildings into a level of their own, /Game/Hoamat/World/Houses/L_MontanBuildings. No map is changed or copied.
#   tools\houses\import-world.ps1 -Source build\world
#   tools\houses\import-world.ps1 -Source build\houses\rooms -Level L_MontanRooms
param([string]$Source = 'build\world', [string]$Level = 'L_MontanBuildings', [int]$Seconds = 540, [string]$Engine = '')
$ErrorActionPreference = 'Stop'
. "$(Split-Path $PSScriptRoot)\jobs\queue.ps1"
Join-Queue 'import' $PSCommandPath $PSBoundParameters
$root = Split-Path (Split-Path $PSScriptRoot)
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
$folder = (Resolve-Path "$root\$Source").Path
$free = (Get-PSDrive C).Free / 1GB
if ($free -lt 42) { throw "Only $([int]$free) GB free" }
$env:HOAMAT_LEVEL = $Level
$env:HOAMAT_WORLD = $folder -replace '\\', '/'
$log = "$folder\import.log"
$run = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -PassThru -ArgumentList @(
    "`"$root\game\Hoamat.uproject`"", '/Engine/Maps/Templates/Template_Default', "-ExecCmds=`"py $(($PSScriptRoot -replace '\\', '/'))/import_world.py`"", '-RenderOffscreen', '-unattended', '-nosplash', '-nosound', "-abslog=`"$log`"")
$null = $run.Handle
if (-not $run.WaitForExit($Seconds * 1000)) { $run.Kill(); Write-Host 'The import took too long' }
Select-String -Path $log -Pattern 'LogPython.*HOAMAT |LogPython: Error' | ForEach-Object { $_.Line -replace '^\[[^\]]*\]\[[^\]]*\]', '' }
git -C $root status --porcelain -- game/Content/Hoamat/Maps game/Content/__ExternalActors__ | Select-Object -First 5
if (-not (Select-String -Path $log -Pattern 'HOAMAT done' -Quiet)) { exit 1 }
