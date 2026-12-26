# Builds the level of the character creator: game/Content/Hoamat/Characters/Creator.
#   tools\build-character-studio.ps1
# Needs a built HoamatEditor target, the built test character (build-character.ps1), Blender and Python with
# numpy and Pillow. Close the editor first.
param([string]$Engine = '', [string]$Python = '', [string]$Blender = "$env:ProgramFiles\Blender Foundation\Blender 5.3\blender.exe")
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue 'import' $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
if (-not $Python) {
    # a worktree uses the Python of the main checkout
    $main = Split-Path (git -C $root rev-parse --path-format=absolute --git-common-dir)
    $Python = @("$root\.venv\Scripts\python.exe", "$main\.venv\Scripts\python.exe") | Where-Object { Test-Path $_ } | Select-Object -First 1
    if (-not $Python) { throw 'No Python found, pass one with numpy and pillow with -Python.' }
}
$build = "$root\build\studio"
Remove-Item -Recurse -Force "$build\textures", "$build\meshes", "$root\game\Content\Hoamat\Characters\Creator" -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force "$build\textures", "$build\meshes" | Out-Null
& $Python "$root\tools\studio\textures.py" "$build\textures"
if ($LASTEXITCODE) { throw 'Cannot make the textures.' }
& $Blender --background --python-exit-code 1 --python "$root\tools\studio\models.py" -- "$build\meshes" | Select-String 'MODEL|Error'
if ($LASTEXITCODE) { throw 'Cannot make the models.' }
$env:HOAMAT_STUDIO = $build -replace '\\', '/'
$log = "$build\import.log"
Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -Wait -ArgumentList @(
    "`"$root\game\Hoamat.uproject`"", '/Engine/Maps/Entry', '-ExecCmds="py make_character_studio.py"', '-RenderOffscreen', '-unattended', '-nosplash', "-abslog=`"$log`"")
Select-String -Path $log -Pattern 'STUDIO |LogPython: Error' | ForEach-Object Line
if (-not (Select-String -Path $log -Pattern 'STUDIO done' -Quiet)) { throw "Build failed, see $log" }
