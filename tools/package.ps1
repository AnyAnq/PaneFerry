[CmdletBinding()]
param([string] $BuildDir = "$PSScriptRoot/../out/x64", [string] $Destination = "$PSScriptRoot/../dist", [switch] $Installer)
$ErrorActionPreference = 'Stop'
& "$PSScriptRoot/check-brand.ps1"
$exe = (Resolve-Path -LiteralPath (Join-Path $BuildDir 'Release/PaneFerry.exe')).Path
$version = [Diagnostics.FileVersionInfo]::GetVersionInfo($exe).ProductVersion
if ($version -notmatch '^\d+\.\d+\.\d+$') { throw "Invalid executable version $version" }
$null = New-Item -ItemType Directory -Path $Destination -Force
$portableExe = Join-Path $Destination 'PaneFerry.exe'
if (!(Test-Path -LiteralPath $portableExe) -or (Get-FileHash -LiteralPath $portableExe).Hash -ne (Get-FileHash -LiteralPath $exe).Hash) {
    Copy-Item -LiteralPath $exe -Destination $portableExe -Force
}
$zip = Join-Path $Destination "PaneFerry-$version-win-x64.zip"
Compress-Archive -LiteralPath @($exe,(Resolve-Path -LiteralPath "$PSScriptRoot/../resources/使用说明.txt").Path,(Resolve-Path -LiteralPath "$PSScriptRoot/../LICENSE").Path) -DestinationPath $zip -Force
Get-FileHash -LiteralPath $zip -Algorithm SHA256

if ($Installer) {
    $compiler = (Get-Command makensis.exe -CommandType Application -ErrorAction Stop).Source
    $setup = Join-Path (Resolve-Path -LiteralPath $Destination).Path "PaneFerry-$version-win-x64-Setup.exe"
    & $compiler /V2 /INPUTCHARSET UTF8 "/DAPP_VERSION=$version" "/DAPP_EXE=$exe" "/DSETUP_EXE=$setup" "$PSScriptRoot/installer.nsi"
    if ($LASTEXITCODE -ne 0) { throw "NSIS failed with exit code $LASTEXITCODE" }
    Get-FileHash -LiteralPath $setup -Algorithm SHA256
}
