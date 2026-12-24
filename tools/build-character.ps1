# Builds the test character and its level: game/Content/Hoamat/Characters/Test.
#   tools\build-character.ps1
# Needs a built HoamatEditor target and the .venv of the map pipeline. Close the editor first.
param([string]$Engine = '', [string]$Python = '', [switch]$LevelOnly)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
if (-not $Python) { $Python = "$root\.venv\Scripts\python.exe" }
$env:HOAMAT_PYTHON = $Python
New-Item -ItemType Directory -Force "$root\build\character" | Out-Null
$log = "$root\build\character\bake.log"
# every run starts from an empty folder; the old assets are in git
if (-not $LevelOnly) {
    Remove-Item -Recurse -Force "$root\game\Content\Hoamat\Characters\Test\Generated" -ErrorAction SilentlyContinue
}
$arguments = @("`"$root\game\Hoamat.uproject`"", '/Engine/Maps/Entry', '-ExecCmds="py bake_character.py"',
    '-RenderOffscreen', '-unattended', '-nosplash', "-abslog=`"$log`"")
if ($LevelOnly) { $arguments += '-LevelOnly' }
Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -Wait -ArgumentList $arguments
Select-String -Path $log -Pattern 'CHARACTER |LogPython: Error' | ForEach-Object Line
if (-not (Select-String -Path $log -Pattern 'CHARACTER done' -Quiet)) { throw "Build failed, see $log" }
