# Makes dist\Zeptar-VERSION-win-x64-setup.exe from dist\Zeptar-VERSION-win-x64.zip, with Inno
# Setup's iscc (on a Windows machine or under wine; release.yml's windows job).
#   packaging\windows\make-installer.ps1 -Version 0.1.0
param([Parameter(Mandatory = $true)][string]$Version)
$ErrorActionPreference = "Stop"
$root = Resolve-Path (Join-Path $PSScriptRoot "..\..")
$name = "Zeptar-$Version-win-x64"
$unpacked = Join-Path $root "build\installer"
if (Test-Path $unpacked) { Remove-Item $unpacked -Recurse -Force }
Expand-Archive (Join-Path $root "dist\$name.zip") $unpacked

$iscc = (Get-Command iscc -ErrorAction SilentlyContinue).Source
if (-not $iscc) { $iscc = "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe" }
# (Inno Setup installed for one user, without administrator)
if (-not (Test-Path $iscc)) { $iscc = "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe" }
if (-not (Test-Path $iscc)) {
    choco install innosetup --no-progress -y
    if ($LASTEXITCODE) { throw "cannot install Inno Setup" }
}

$env:ZEPTAR_VERSION = $Version
$env:ZEPTAR_STAGE = Join-Path $unpacked $name
$env:ZEPTAR_OUT = Join-Path $root "dist"
& $iscc /Q (Join-Path $PSScriptRoot "zeptar.iss")
if ($LASTEXITCODE) { throw "iscc failed" }
