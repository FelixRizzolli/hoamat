# Imports the things of the jobs (crates, sacks, barrels) from assets\job-things. No map is changed.
param([int]$Seconds = 240, [string]$Engine = 'C:\Users\elisa\Epic Games\UE_5.9')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\..\..\jobs\queue.ps1"
Join-Queue 'import' $PSCommandPath $PSBoundParameters
$root = Split-Path (Split-Path (Split-Path $PSScriptRoot))
$folder = (Resolve-Path "$root\assets\job-things").Path
$env:HOAMAT_THINGS = $folder -replace '\\', '/'
New-Item -ItemType Directory -Force "$root\build\job-things" | Out-Null
$log = "$root\build\job-things\import.log"
$run = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -PassThru -ArgumentList @(
    "`"$root\game\Hoamat.uproject`"", '/Engine/Maps/Templates/Template_Default', "-ExecCmds=`"py $(($PSScriptRoot -replace '\\', '/'))/import_things.py`"", '-RenderOffscreen', '-unattended', '-nosplash', '-nosound', "-abslog=`"$log`"")
$null = $run.Handle
if (-not $run.WaitForExit($Seconds * 1000)) { $run.Kill(); Write-Host 'The import took too long' }
Select-String -Path $log -Pattern 'LogPython.*HOAMAT |LogPython: Error' | ForEach-Object { $_.Line -replace '^\[[^\]]*\]\[[^\]]*\]', '' }
if (-not (Select-String -Path $log -Pattern 'HOAMAT done' -Quiet)) { exit 1 }
