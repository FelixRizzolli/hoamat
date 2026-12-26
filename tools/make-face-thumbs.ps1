# Small pictures of the faces "Face 1" to "Face 10" for the interface. Needs the built character
# (tools\build-character.ps1) and runs the game once.
[CmdletBinding()]
param([string]$Engine = '', [string]$Python = '')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
if (-not $Python) { $Python = "$root\.venv\Scripts\python.exe" }
$pictures = "$root\build\character\face_thumbs"
$list = "$root\build\character\face_thumbs.json"
New-Item -ItemType Directory -Force $pictures | Out-Null
& $Python "$root\tools\make_face_thumbs.py" list $list $pictures
if ($LASTEXITCODE) { throw 'Cannot write the picture list.' }
& "$PSScriptRoot\test-character.ps1" -Engine $Engine -Python $Python $list
if ($LASTEXITCODE) { throw 'Cannot take the pictures.' }
& $Python "$root\tools\make_face_thumbs.py" make $pictures
if ($LASTEXITCODE) { throw 'Cannot make the thumbnails.' }
