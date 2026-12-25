# Takes the finished people from another checkout of this repository, instead of baking them for an hour.
#   tools\copy-character.ps1 -From C:\path\to\other\checkout
# Close the editor first. The code of both has to fit together: the same branch, or one merged into the other.
param([Parameter(Mandatory)][string]$From)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
if ((Resolve-Path $From).Path -eq (Resolve-Path $root).Path) { throw 'This is the same folder.' }
$characters = 'game\Content\Hoamat\Characters'
foreach ($name in 'Man', 'Woman') {
    if (-not (Test-Path "$From\$characters\Test\Generated\$name\DA_Person.uasset")) { throw "$name is not finished in $From" }
}
# people, level of the creator, small pictures of the interface, shapes for -ClothesOnly
foreach ($folder in "$characters\Test\Generated", "$characters\Creator", "$characters\Catalog\Thumbs", 'build\character\ends') {
    if (-not (Test-Path "$From\$folder")) { Write-Host "not there: $folder"; continue }
    robocopy "$From\$folder" "$root\$folder" /MIR /MT:8 /NFL /NDL /NJH /NJS /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "Copying $folder failed" }
    Write-Host "copied: $folder"
}
exit 0
