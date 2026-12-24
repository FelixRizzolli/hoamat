# Models and imports the clothes again, without sculpting the people anew.
#   tools\build-clothes.ps1
# Needs a built HoamatEditor, Blender 5.3 and the people of tools\build-character.ps1. Close the editor first.
param([string]$Engine = '')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
New-Item -ItemType Directory -Force "$root\build\character" | Out-Null
$log = "$root\build\character\clothes.log"
$arguments = @("`"$root\game\Hoamat.uproject`"", '/Engine/Maps/Entry', '-ExecCmds="py bake_clothes.py"',
    '-RenderOffscreen', '-unattended', '-nosplash', "-abslog=`"$log`"")
Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -Wait -ArgumentList $arguments
Select-String -Path $log -Pattern 'CHARACTER |LogPython: Error' | ForEach-Object Line
if (-not (Select-String -Path $log -Pattern 'CHARACTER done' -Quiet)) { throw "Build failed, see $log" }
