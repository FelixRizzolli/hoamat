# Builds the test character and its level: game/Content/Hoamat/Characters/Test.
#   tools\build-character.ps1             everything
#   tools\build-character.ps1 -HairOnly   only the hair, on people that are there already
#   tools\build-character.ps1 -ClothesOnly   only the clothes, on people that are there already
#   tools\build-character.ps1 -Person Woman   only this person, the other one stays as it is
# Needs a built HoamatEditor target and the optional MetaHuman content of the engine. Close the editor first.
param([string]$Engine = '', [switch]$LevelOnly, [switch]$HairOnly, [switch]$ClothesOnly, [string]$Person = '', [string]$Python = '', [int]$MaxMemoryGB = 90, [int]$MaxMinutes = 90)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue $(if ($LevelOnly -or $HairOnly) { 'import' } else { 'bake' }) $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
New-Item -ItemType Directory -Force "$root\build\character" | Out-Null
# every run starts from an empty folder; the old assets are in git
if (-not ($LevelOnly -or $HairOnly -or $ClothesOnly)) {
    Remove-Item -Recurse -Force "$root\game\Content\Hoamat\Characters\Test\Generated\$Person" -ErrorAction SilentlyContinue
}
if (-not ($LevelOnly -or $HairOnly -or $ClothesOnly)) {
    # the pictures for tattoos and skin marks, drawn by script (needs numpy and pillow)
    if (-not $Python) {
        $main = Split-Path (git -C $root rev-parse --path-format=absolute --git-common-dir)
        $Python = @("$root\.venv\Scripts\python.exe", "$main\.venv\Scripts\python.exe") | Where-Object { Test-Path $_ } | Select-Object -First 1
        if (-not $Python) { $Python = 'python' }
    }
    & $Python "$root\tools\make_skin_art.py" "$root\build\character\skin_art"
    if ($LASTEXITCODE) { throw 'The skin pictures could not be drawn, pass a Python with numpy and pillow with -Python.' }
}
if ($ClothesOnly) {
    foreach ($one in @('Man', 'Woman') | Where-Object { -not $Person -or $_ -eq $Person }) {
        Remove-Item -Recurse -Force "$root\game\Content\Hoamat\Characters\Test\Generated\$one\Clothes" -ErrorAction SilentlyContinue
    }
}
if ($HairOnly) {
    # existing assets cannot be created again
    foreach ($one in @('Man', 'Woman') | Where-Object { -not $Person -or $_ -eq $Person }) {
        $folder = "$root\game\Content\Hoamat\Characters\Test\Generated\$one"
        Remove-Item -Recurse -Force "$folder\Grooms", "$folder\DA_Hair.uasset" -ErrorAction SilentlyContinue
    }
}
$arguments = @("`"$root\game\Hoamat.uproject`"", '/Engine/Maps/Entry', '-ExecCmds="py bake_character.py"',
    '-RenderOffscreen', '-unattended', '-nosplash',
    # reads the braids that tools/hair/braids.py writes
    '-EnablePlugins=AlembicHairImporter')
# One editor for each part of a person and one for the level. A part takes tens of GB of memory, and the swap
# file that this fills takes the disk with it; all of it is free again when the process ends.
$parts = @('BodyOnly', 'ClothesOnly', 'HairOnly')
if ($HairOnly -or $ClothesOnly) { $parts = @(if ($ClothesOnly) { 'ClothesOnly' }; if ($HairOnly) { 'HairOnly' }) }
$steps = @('level')
if (-not $LevelOnly) {
    $settings = Get-Content "$root\game\Content\Python\character.json" -Raw -Encoding UTF8 | ConvertFrom-Json
    $steps = @(foreach ($one in $settings.people.name | Where-Object { -not $Person -or $_ -eq $Person }) { foreach ($part in $parts) { "$one-$part" } }) + $steps
}
foreach ($step in $steps) {
    $log = "$root\build\character\bake-$step.log"
    Remove-Item $log -ErrorAction SilentlyContinue
    $name, $part = $step -split '-'
    $env:HOAMAT_BAKE = $name
    $only = @(if ($part) { "-$part" })
    $run = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -PassThru -ArgumentList ($arguments + $only + "-abslog=`"$log`"")
    $peak = [long]0
    $began = Get-Date
    while (-not $run.HasExited) {
        $run.Refresh()
        $peak = [Math]::Max($peak, [long]$run.PrivateMemorySize64)
        # better to stop than to fill the disk; this is the editor started above and no other
        if ($peak -gt $MaxMemoryGB * 1GB) { Stop-Process -Id $run.Id -Force; Write-Host "stopped, more than $MaxMemoryGB GB" }
        elseif (((Get-Date) - $began).TotalMinutes -gt $MaxMinutes) { Stop-Process -Id $run.Id -Force; Write-Host "stopped after $MaxMinutes minutes" }
        Start-Sleep -Seconds 2
    }
    Remove-Item Env:HOAMAT_BAKE
    Select-String -Path $log -Pattern 'CHARACTER |LogPython: Error' | ForEach-Object Line
    Write-Host ('MEMORY {0}: peak {1:N1} GB private' -f $step, ($peak / 1GB))
    if (-not (Select-String -Path $log -Pattern 'CHARACTER done' -Quiet)) { throw "Build of $step failed, see $log" }
}
