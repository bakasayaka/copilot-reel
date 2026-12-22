# Run between signing the packages and gh release create:
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\check-release.ps1 -Tag v0.3.18
#
# Installed reels accept a package only from the certificate its tag announces (kTrustedSigners in
# src\updates.h: the first for v, the last for r). A package without a timestamp stops installing on the day
# that certificate expires, and from then on nothing can sign it again. So both are checked here.
param([Parameter(Mandatory)][ValidatePattern('^[vr]\d+\.\d+\.\d+(\.\d+)?$')][string]$Tag)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$version = $Tag.Substring(1)
if ($version.Split('.').Count -eq 3) { $version += '.0' }
$source = Get-Content -LiteralPath (Join-Path $root 'src\updates.h') -Raw -Encoding UTF8
$trusted = @([regex]::Matches($source, 'L"([0-9A-F]{40})"') | ForEach-Object { $_.Groups[1].Value })
$signer = if ($Tag[0] -eq 'v') { $trusted[0] } else { $trusted[-1] }
foreach ($architecture in 'x64', 'arm64') {
    $package = Join-Path $root "artifacts\CopilotReel_${version}_$architecture.msix"
    if (-not (Test-Path -LiteralPath $package)) { throw "$package does not exist." }
    $signature = Get-AuthenticodeSignature -LiteralPath $package
    if (-not $signature.SignerCertificate) { throw "$package is not signed." }
    if ($signature.SignerCertificate.Thumbprint -ne $signer) { throw "$package is signed by $($signature.SignerCertificate.Thumbprint), but $Tag announces $signer." }
    if (-not $signature.TimeStamperCertificate) { throw "$package has no timestamp. Sign it again with /tr http://timestamp.digicert.com /td SHA256." }
    if ($signature.Status -ne 'Valid') { throw "${package}: $($signature.StatusMessage)" }
    Write-Output "$architecture package: signed by $signer, timestamped"
}
$certificate = Get-ChildItem -LiteralPath (Join-Path $root 'artifacts\signing') -Filter *.cer |
    Where-Object { (Get-PfxCertificate -LiteralPath $_.FullName).Thumbprint -eq $signer }
if (-not $certificate) { throw "The public certificate $signer is not in artifacts\signing." }
Write-Output "Attach to the release: $($certificate.Name)"
