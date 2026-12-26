# Imports the rock, nets and fences of a built area into its map (after import-area.ps1). Close the Unreal editor first.
#   tools\import-rock.ps1 auer-montan
# -Ground imports the area itself first (the same as import-area.ps1, but with a time limit of -Minutes).
# -Test -Map <map> takes pictures and measures frame times and collision instead (build\<area>\rock\test).
param([string]$Area = 'auer-montan', [string]$Engine = '', [switch]$Test, [string]$Map = '', [switch]$Ground, [int]$Minutes = 9)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue $(if ($Test) { 'render' } else { 'import' }) $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
$source = "$root\build\$Area"
if (-not (Test-Path "$source\rock\rock.json")) { throw "$source\rock is missing. Run pipeline\build_rock.py first." }
$env:HOAMAT_AREA = $source -replace '\\', '/'
$log = "$source\import-rock.log"
$script, $start = 'import_rock.py', '/Engine/Maps/Templates/Template_Default'
if ($Ground) { $script, $log = 'import_area.py', "$source\import.log" }
if ($Test) {
    if (-not $Map) { throw 'Which map? Pass -Map.' }
    $script, $start, $log = 'test_rock.py', $Map, "$source\test-rock.log"
    New-Item -ItemType Directory -Force "$source\rock\test" | Out-Null
}
$editor = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -PassThru -ArgumentList @(
    "`"$root\game\Hoamat.uproject`"", $start, "-ExecCmds=`"py $script`"", '-RenderOffscreen', '-unattended', '-nosplash', "-abslog=`"$log`"")
$null = $editor.Handle
try { $editor.PriorityClass = 'BelowNormal' } catch { }
"editor $($editor.Id)"
if (-not $editor.WaitForExit($Minutes * 60000)) { $editor.Kill(); Write-Host "Stopped after $Minutes minutes" }
Select-String -Path $log -Pattern 'HOAMAT |LogPython: Error|Failed to compile Material|error X[0-9]' | ForEach-Object Line
if (-not (Select-String -Path $log -Pattern 'HOAMAT done' -Quiet)) { throw "Failed, see $log" }
