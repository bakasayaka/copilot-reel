param(
    # Package, sign and install even when the installed reel already runs this build.
    [switch]$Force
)
# Reinstalls Copilot Reel on the maintainer's machine from the current commit, as AGENTS.md asks after
# every push: build Release x64; unless the installed reel already runs that executable, package it,
# sign it with the development certificate and install it with tools\install-development.ps1, which
# backs up and restores the configuration; start the reel in the background when it is not running;
# and end with tools\test.ps1 -Tier installed. Every step writes its own log under
# artifacts\qa\reinstall-<stamp>\, the run ends with one summary.json that names the check's own
# summary.json, and the exit status is 1 when a step failed. The run leaves artifacts\ as it found it:
# package.ps1 writes artifacts\CopilotReel_<version>_x64.msix, which at an unchanged version is the
# released package, so a file already there is set aside first and put back at the end, and the new
# package is moved into the run's folder.
$ErrorActionPreference = 'Stop'
if ($PSVersionTable.PSEdition -ne 'Desktop') {
    throw 'Run this script with Windows PowerShell: powershell -NoProfile -ExecutionPolicy Bypass -File tools\reinstall.ps1'
}
$root = Split-Path -Parent $PSScriptRoot
$signtool = 'tools\local\sdk\c\bin\10.0.26100.0\x64\signtool.exe'
$certificate = 'artifacts\signing\CopilotReel-Development.pfx'
if (-not (Test-Path -LiteralPath (Join-Path $root $signtool))) { throw "$signtool is missing; run tools\bootstrap-toolchain.ps1." }
if (-not (Test-Path -LiteralPath (Join-Path $root $certificate))) {
    throw "$certificate is missing. This script reinstalls the maintainer's machine, whose development certificate signs the package; a contributor's machine follows its own setup."
}
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$evidence = Join-Path $root "artifacts\qa\reinstall-$stamp"
New-Item -ItemType Directory -Path $evidence -Force | Out-Null
$steps = New-Object System.Collections.Generic.List[object]
$powershell = 'powershell.exe -NoProfile -ExecutionPolicy Bypass -File'

# Runs one command line through cmd, as tools\test.ps1 does, so stdout and stderr land in one log
# without PowerShell turning native stderr into errors; returns whether it exited with 0.
function Invoke-Step([string]$Name, [string]$CommandLine) {
    $log = Join-Path $evidence "$Name.log"
    $started = Get-Date
    Push-Location $root
    try { & cmd.exe /d /c "$CommandLine > `"$log`" 2>&1"; $status = $LASTEXITCODE }
    finally { Pop-Location }
    $seconds = [math]::Round(((Get-Date) - $started).TotalSeconds, 1)
    $steps.Add([pscustomobject][ordered]@{ name = $Name; passed = $status -eq 0; exitCode = $status; seconds = $seconds; log = $log })
    Write-Host ("[{0}] {1} ({2} s)" -f $Name, $(if ($status -eq 0) { 'passed' } else { 'FAILED' }), $seconds)
    if ($status -ne 0) {
        Write-Host "  log: $log"
        # A failing script's error or a tool's last message ends the log. Console programs write it in the
        # console's code page, localized PowerShell messages included.
        $lines = if (Test-Path -LiteralPath $log) { [System.IO.File]::ReadAllLines($log, [Console]::OutputEncoding) } else { @() }
        @($lines | Where-Object { $_.Trim() } | Select-Object -Last 10) | ForEach-Object { Write-Host "  $_" }
    }
    return $status -eq 0
}

function Get-Sha256([string]$Path) {
    if ($Path -and (Test-Path -LiteralPath $Path)) { (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash } else { $null }
}

# The installed package's executable, or $null when Copilot Reel is not installed.
function Get-InstalledExecutable {
    $installed = Get-AppxPackage -Name 'CopilotReel.Desktop' | Select-Object -First 1
    if ($installed) { Join-Path $installed.InstallLocation 'CopilotReel.exe' } else { $null }
}

function Test-Running([string]$Path) {
    [bool]$Path -and @(Get-Process -Name 'CopilotReel' -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $Path }).Count -gt 0
}

# Moves the package this run built from artifacts\ into the run's folder and puts back the file that
# was set aside before packaging; returns whether that worked.
function Restore-Artifacts {
    if (-not $package) { return $true }
    $target = Join-Path $root $package
    try {
        if (Test-Path -LiteralPath $target) {
            $moved = Join-Path $evidence (Split-Path -Leaf $package)
            Move-Item -LiteralPath $target -Destination $moved -Force
            $script:package = $moved
        } else {
            $script:package = $null
        }
        if ($kept) {
            Move-Item -LiteralPath $kept -Destination $target
            $script:kept = $null
            Write-Host "[package] put back $target"
        }
        return $true
    } catch {
        Write-Host "[package] FAILED to restore artifacts: $($_.Exception.Message)"
        if ($kept) { Write-Host "  the file set aside is $kept; move it back to $target" }
        return $false
    }
}

# Writes summary.json and ends the run: exit status 0 when every step passed, 1 otherwise.
function Complete-Reinstall([bool]$Passed) {
    if (-not (Restore-Artifacts)) { $Passed = $false }
    $summary = [ordered]@{ passed = $Passed; started = $stamp; commit = $commit; dirty = $dirty; pushed = $pushed
        executableSha256 = $built; installedBefore = $before; reinstalled = $reinstall; package = $package
        setAside = $setAside; check = $check; steps = $steps }
    $summaryPath = Join-Path $evidence 'summary.json'
    $summary | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath $summaryPath -Encoding UTF8
    Write-Host ("reinstall {0}: {1}" -f $(if ($Passed) { 'passed' } else { 'FAILED' }), $summaryPath)
    if ($check) { Write-Host "check: $check" }
    exit [int](-not $Passed)
}

$commit = (& git -C $root rev-parse --short HEAD)
$dirty = [bool](& git -C $root status --porcelain)
$pushed = [bool](& git -C $root branch -r --contains HEAD)
if ($dirty) { Write-Warning 'The working tree has uncommitted changes, so the installed reel will match no pushed commit.' }
elseif (-not $pushed) { Write-Warning 'No remote branch known to this clone contains HEAD; AGENTS.md reinstalls from the pushed commit.' }
$built = $null; $before = $null; $reinstall = $false; $package = $null; $kept = $null; $setAside = $null; $check = $null

if (-not (Invoke-Step 'build' "$powershell tools\build.ps1 -Configuration Release -Architecture x64")) { Complete-Reinstall $false }
$built = Get-Sha256 (Join-Path $root 'build\Release\CopilotReel.exe')
$before = Get-Sha256 (Get-InstalledExecutable)
# Release builds are reproducible, so an installed reel with the built hash already runs this commit.
$reinstall = $Force -or $before -ne $built
if ($reinstall) {
    $manifest = [xml](Get-Content -LiteralPath (Join-Path $root 'packaging\AppxManifest.xml') -Raw -Encoding UTF8)
    $package = "artifacts\CopilotReel_$($manifest.Package.Identity.Version)_x64.msix"
    # At an unchanged version this path holds the released package; keep it out of package.ps1's way.
    $target = Join-Path $root $package
    if (Test-Path -LiteralPath $target) {
        $setAside = $target
        $kept = Join-Path $evidence ('set-aside-' + (Split-Path -Leaf $package))
        Move-Item -LiteralPath $target -Destination $kept
        Write-Host "[package] set aside $target in $kept; it is put back at the end"
    }
    if (-not (Invoke-Step 'package' "$powershell tools\package.ps1")) { Complete-Reinstall $false }
    # Without a timestamp the package stops installing once the certificate expires.
    if (-not (Invoke-Step 'sign' "$signtool sign /fd SHA256 /tr http://timestamp.digicert.com /td SHA256 /f $certificate $package")) { Complete-Reinstall $false }
    if (-not (Invoke-Step 'install' "$powershell tools\install-development.ps1 -PackagePath $package")) { Complete-Reinstall $false }
} else {
    Write-Host '[install] skipped: the installed reel already runs this build'
}
if (-not (Test-Running (Get-InstalledExecutable))) {
    if (-not (Invoke-Step 'open' "$powershell tools\open-installed.ps1 -View Background")) { Complete-Reinstall $false }
}
$checkStarted = Get-Date
$checked = Invoke-Step 'check' "$powershell tools\test.ps1 -Tier installed"
$report = Get-ChildItem -LiteralPath (Join-Path $root 'artifacts\qa') -Directory -Filter 'test-*' |
    Where-Object { $_.CreationTime -ge $checkStarted } | Sort-Object Name | Select-Object -Last 1
if ($report) { $check = Join-Path $report.FullName 'summary.json' }
Complete-Reinstall $checked
