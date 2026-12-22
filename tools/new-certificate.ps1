# Creates the certificate that signs the packages once the one before it has expired. The maintainer ran
# it on 2026-12-22 for the successor of the certificate that expires on 2027-01-17. It runs in a terminal,
# from the repository's folder, and asks for a password:
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\new-certificate.ps1
#
# The subject stays the same, because Windows derives the package family name from it: installed reels
# update in place and keep their settings. The private key stays in this user's certificate store, where
# tools\package.ps1 -CertificateThumbprint signs with it and nothing can export it again. Its only copy
# is a .pfx under that password in -Backup, to be moved off this PC. The public .cer goes to
# artifacts\signing and into the releases; its thumbprint goes into kTrustedSigners (src\updates.h).
param(
    [string]$Backup = (Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'CopilotReel-signing'),
    [ValidateRange(1, 30)][int]$Years = 10
)
$ErrorActionPreference = 'Stop'
function Read-Password([string]$Prompt) {
    $secure = Read-Host -AsSecureString $Prompt
    [pscustomobject]@{ Secure = $secure; Text = (New-Object System.Net.NetworkCredential('', $secure)).Password }
}
$public = Join-Path (Split-Path -Parent $PSScriptRoot) 'artifacts\signing'
New-Item -ItemType Directory -Force -Path $Backup, $public | Out-Null
$until = (Get-Date).AddYears($Years)
$copy = Join-Path $Backup "CopilotReel-$($until.Year).pfx"
$cer = Join-Path $public "CopilotReel-$($until.Year).cer"
foreach ($path in $copy, $cer) {
    if (Test-Path -LiteralPath $path) { throw "$path exists, so the successor has already been created. Nothing was changed." }
}
$password = Read-Password 'Password for the copy of the private key (at least 12 characters)'
if ($password.Text.Length -lt 12) { throw 'The password is too short; nothing was created.' }
if ((Read-Password 'The same password again').Text -cne $password.Text) { throw 'The passwords differ; nothing was created.' }

$certificate = New-SelfSignedCertificate -Type Custom -Subject 'CN=CopilotReel Development' -FriendlyName 'Copilot Reel signing' `
    -KeyAlgorithm RSA -KeyLength 3072 -HashAlgorithm SHA256 -KeyUsage DigitalSignature -KeyExportPolicy Exportable `
    -CertStoreLocation Cert:\CurrentUser\My -NotAfter $until `
    -TextExtension @('2.5.29.37={text}1.3.6.1.5.5.7.3.3', '2.5.29.19={text}')
Export-PfxCertificate -Cert $certificate -FilePath $copy -Password $password.Secure -NoClobber | Out-Null
Export-Certificate -Cert $certificate -FilePath $cer -NoClobber | Out-Null
# The key goes back into the store from the copy, which proves the copy and makes the key not exportable.
Remove-Item -LiteralPath "Cert:\CurrentUser\My\$($certificate.Thumbprint)" -DeleteKey
$stored = Import-PfxCertificate -FilePath $copy -Password $password.Secure -CertStoreLocation Cert:\CurrentUser\My
if (-not $stored.HasPrivateKey -or $stored.Thumbprint -ne $certificate.Thumbprint) { throw "The key could not be read back from $copy." }
Write-Output "Thumbprint: $($stored.Thumbprint)"
Write-Output "Valid until: $($stored.NotAfter.ToString('yyyy-MM-dd'))"
Write-Output "Public certificate: $cer"
Write-Output "Copy of the private key: $copy  (move it off this PC and keep the password apart from it)"
