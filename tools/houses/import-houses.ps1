# Imports the houses of a town into a level of its own that lies on top of the map. No map is changed.
#   tools\houses\import-houses.ps1 -Town montan -Ground build\auer-montan\heightmap.png
# The sets are made by the house builder and lie in build\houses\<town>. -Ground is the heightmap the map was made from.
param([Parameter(Mandatory)][ValidateSet('montan', 'auer', 'auer_church', 'neumarkt')][string]$Town, [Parameter(Mandatory)][string]$Ground, [int]$Seconds = 1800)
$ErrorActionPreference = 'Stop'
. "$(Split-Path $PSScriptRoot)\jobs\queue.ps1"
Join-Queue 'import' $PSCommandPath $PSBoundParameters
$root = Split-Path (Split-Path $PSScriptRoot)
# start of the sha256 of the heightmaps the houses fit: before and after the repair of the road at -3648, 18605, 39 m from the next house, the last one with the rock
$placedOn = 'd13750697a48116c', '3f77a38d9d9ef040', 'ed89f51df3828534'
if ($placedOn -notcontains (Get-FileHash $Ground -Algorithm SHA256).Hash.ToLower().Substring(0, 16)) { throw "$Ground is other ground than the houses were placed on" }
if ((Get-PSDrive C).Free / 1GB -lt 50) { throw 'Less than 50 GB free' }
$level = @{ montan = 'L_HousesMontan'; auer = 'L_HousesAuer'; auer_church = 'L_HousesAuerChurch'; neumarkt = 'L_HousesNeumarkt' }[$Town]
& "$PSScriptRoot\import-world.ps1" -Source "build\houses\$Town" -Level $level -Seconds $Seconds
$log = "$root\build\houses\$Town\import.log"
if (-not (Select-String -Path $log -Pattern 'HOAMAT done' -Quiet) -or (Select-String -Path $log -Pattern 'HOAMAT failed' -Quiet)) { throw "$Town failed, see $log" }
$changed = git -C $root status --porcelain -- game/Content/Hoamat/Maps game/Content/__ExternalActors__
if ($changed) { throw "Files of the map changed: $($changed | Select-Object -First 3)" }
$new = Get-ChildItem "$root\game\Content\Hoamat\World\Houses" -Recurse -File
'{0} files, {1:n0} MB, largest {2:n0} MB' -f $new.Count, (($new | Measure-Object Length -Sum).Sum / 1MB), (($new | Measure-Object Length -Maximum).Maximum / 1MB)
