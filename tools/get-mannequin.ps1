# Copies the parts of Epic's mannequin that the stand-in body of a person needs from the engine's
# templates to game\Content\Characters\Mannequins. Existing files stay as they are.
#   tools\get-mannequin.ps1 [-Engine <folder>]
param([string]$Engine = '')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
$from = "$Engine\Templates\TemplateResources\High\Characters\Content\Mannequins"
if (-not (Test-Path $from)) { throw "No mannequin in $from. Install the templates of the engine." }
$to = "$root\game\Content\Characters\Mannequins"
$count = 0
$ways = 'Fwd', 'Fwd_Left', 'Fwd_Right', 'Left', 'Right', 'Bwd', 'Bwd_Left', 'Bwd_Right'
$files = @('Meshes\SKM_Manny_Simple', 'Meshes\SKM_Quinn_Simple', 'Meshes\SK_Mannequin', 'Rigs\PA_Mannequin',
    'Materials\M_Mannequin', 'Materials\Manny\MI_Manny_01_New', 'Materials\Manny\MI_Manny_02_New',
    'Materials\Quinn\MI_Quinn_01', 'Materials\Quinn\MI_Quinn_02', 'Textures\Shared\T_UE_Logo_M',
    'Anims\Unarmed\MM_Idle', 'Anims\Unarmed\Jump\MM_Jump', 'Anims\Unarmed\Jump\MM_Fall_Loop')
$files += 'T_Manny_01_BN', 'T_Manny_01_D', 'T_Manny_01_MRA', 'T_Manny_02_BN', 'T_Manny_02_D', 'T_Manny_02_MRA' | ForEach-Object { "Textures\Manny\$_" }
$files += 'T_Quinn_01_D', 'T_Quinn_01_MRA', 'T_Quinn_01_N', 'T_Quinn_02_D', 'T_Quinn_02_MRA', 'T_Quinn_02_N' | ForEach-Object { "Textures\Quinn\$_" }
$files += 1..3 | ForEach-Object { "Anims\Unarmed\Attack\MM_Attack_0$_" }
$files += $ways | ForEach-Object { "Anims\Unarmed\Walk\MF_Unarmed_Walk_$_"; "Anims\Unarmed\Jog\MF_Unarmed_Jog_$_" }
foreach ($file in $files) {
    $target = "$to\$file.uasset"
    # a small file is only a pointer of git lfs
    if (-not (Test-Path $target) -or (Get-Item $target).Length -lt 200) {
        New-Item -ItemType Directory -Force (Split-Path $target) | Out-Null
        Copy-Item "$from\$file.uasset" $target -Force
        $count++
    }
}
Write-Host "$count files copied to $to"
