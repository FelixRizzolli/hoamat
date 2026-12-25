# Small pictures of the clothes and accessories for the interface. Needs the built character
# (tools\build-character.ps1) and runs the game once.
[CmdletBinding()]
param([string]$Engine = '', [string]$Python = '')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
if (-not $Python) { $Python = "$root\.venv\Scripts\python.exe" }
$pictures = "$root\build\character\thumbs-clothes"
$list = "$root\build\character\thumbs-clothes.json"
New-Item -ItemType Directory -Force $pictures | Out-Null
& $Python "$root\tools\make_clothes_thumbs.py" list $list $pictures
if ($LASTEXITCODE) { throw 'Cannot write the picture list.' }
& "$PSScriptRoot\test-character.ps1" -Engine $Engine -Python $Python $list
& $Python "$root\tools\make_clothes_thumbs.py" make $pictures
if ($LASTEXITCODE) { throw 'Cannot make the thumbnails.' }
