# Builds the test character and its level: game/Content/Hoamat/Characters/Test.
#   tools\build-character.ps1             everything
#   tools\build-character.ps1 -HairOnly   only the hair, on people that are there already
# Needs a built HoamatEditor target and the optional MetaHuman content of the engine. Close the editor first.
param([string]$Engine = '', [switch]$LevelOnly, [switch]$HairOnly, [string]$Python = '')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
New-Item -ItemType Directory -Force "$root\build\character" | Out-Null
$log = "$root\build\character\bake.log"
# every run starts from an empty folder; the old assets are in git
if (-not ($LevelOnly -or $HairOnly)) {
    Remove-Item -Recurse -Force "$root\game\Content\Hoamat\Characters\Test\Generated" -ErrorAction SilentlyContinue
}
if (-not ($LevelOnly -or $HairOnly)) {
    # the pictures for tattoos and skin marks, drawn by script (needs numpy and pillow)
    if (-not $Python) {
        $main = Split-Path (git -C $root rev-parse --path-format=absolute --git-common-dir)
        $Python = @("$root\.venv\Scripts\python.exe", "$main\.venv\Scripts\python.exe") | Where-Object { Test-Path $_ } | Select-Object -First 1
        if (-not $Python) { $Python = 'python' }
    }
    & $Python "$root\tools\make_skin_art.py" "$root\build\character\skin_art"
    if ($LASTEXITCODE) { throw 'The skin pictures could not be drawn, pass a Python with numpy and pillow with -Python.' }
}
if ($HairOnly) {
    # existing assets cannot be created again
    foreach ($person in 'Man', 'Woman') {
        $folder = "$root\game\Content\Hoamat\Characters\Test\Generated\$person"
        Remove-Item -Recurse -Force "$folder\Grooms", "$folder\DA_Hair.uasset" -ErrorAction SilentlyContinue
    }
}
$arguments = @("`"$root\game\Hoamat.uproject`"", '/Engine/Maps/Entry', '-ExecCmds="py bake_character.py"',
    '-RenderOffscreen', '-unattended', '-nosplash', "-abslog=`"$log`"",
    # reads the braids that tools/hair/braids.py writes
    '-EnablePlugins=AlembicHairImporter')
if ($LevelOnly) { $arguments += '-LevelOnly' }
if ($HairOnly) { $arguments += '-HairOnly' }
Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -Wait -ArgumentList $arguments
Select-String -Path $log -Pattern 'CHARACTER |LogPython: Error' | ForEach-Object Line
if (-not (Select-String -Path $log -Pattern 'CHARACTER done' -Quiet)) { throw "Build failed, see $log" }
