# Makes the materials of the stand-in people in game\Content\Hoamat\People. Close the Unreal editor first.
#   tools\make-people-materials.ps1
# The bodies also need the mannequin: tools\get-mannequin.ps1
param([string]$Engine = '')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue 'import' $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
New-Item -ItemType Directory -Force "$root\build\people-test" | Out-Null
$log = "$root\build\people-test\materials.log"
$run = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" -PassThru -ArgumentList @(
    "`"$root\game\Hoamat.uproject`"", '-run=pythonscript', "`"-script=$($root -replace '\\', '/')/tools/people/make_materials.py`"", '-unattended', '-nopause', '-nosplash', '-nosound', '-AllowCommandletRendering', "-abslog=`"$log`"")
$run.PriorityClass = 'BelowNormal'
# with an empty shader cache this takes up to 10 minutes; the editor may need long to close, so the log decides
for ($i = 0; $i -lt 180 -and -not $run.HasExited; $i++) {
    if ((Test-Path $log) -and (Select-String -Path $log -Pattern 'HOAMAT done' -Quiet)) { [void]$run.WaitForExit(20000); break }
    [void]$run.WaitForExit(5000)
}
if (-not $run.HasExited) { $run.Kill() }
Select-String -Path $log -Pattern 'HOAMAT |LogPython: Error|LogMaterial: (Error|Warning)' | ForEach-Object Line
if (-not (Select-String -Path $log -Pattern 'HOAMAT done' -Quiet)) { throw "The materials could not be made, see $log" }
