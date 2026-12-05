<#
.SYNOPSIS
  Publishes an already built Windows package to the GitHub release of this repo.

.DESCRIPTION
  The runtime is built from the maintainer's own EBOOT, so this runs locally
  after launcher/packaging/package_windows.ps1. It refuses to mark a prerelease
  version as a stable release, and it checks SHA256SUMS.txt before uploading.

  Repository:
    GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled
#>
param(
    [Parameter(Mandatory = $true)][string]$Tag,
    [string]$Title = "",
    [string]$NotesFile = "",
    [switch]$Prerelease,
    [string]$DistDir = ""
)

$ErrorActionPreference = "Stop"
$LauncherRoot = Split-Path -Parent $PSScriptRoot
$RepoRoot = Split-Path -Parent $LauncherRoot
if (-not $DistDir) { $DistDir = Join-Path $RepoRoot "build\dist" }

$verified = & (Join-Path $PSScriptRoot "verify_release_tag.ps1") -Tag $Tag
$versionLine = $verified | Where-Object { $_ -like "VERSION=*" } | Select-Object -First 1
$preLine = $verified | Where-Object { $_ -like "PRERELEASE=*" } | Select-Object -First 1
$Version = $versionLine.Substring("VERSION=".Length)
$TagIsPrerelease = $preLine -eq "PRERELEASE=yes"
if ($TagIsPrerelease) { $Prerelease = $true }

$ZipName = "Sonic4RecompLauncher_Windows_x64_v$Version.zip"
$ZipPath = Join-Path $DistDir $ZipName
$SumsPath = Join-Path $DistDir "SHA256SUMS.txt"
if (-not (Test-Path $ZipPath)) { throw "Windows asset not found: $ZipPath" }
if (-not (Test-Path $SumsPath)) { throw "SHA256SUMS.txt not found next to the ZIP" }

$actual = (Get-FileHash $ZipPath -Algorithm SHA256).Hash.ToLower()
$match = Select-String -Path $SumsPath -Pattern ("^" + [regex]::Escape($actual) + "  " + [regex]::Escape($ZipName) + "\s*$")
if (-not $match) {
    throw "SHA256SUMS.txt does not contain the GNU line for $ZipName ($actual)"
}

if (-not $Title) {
    $Title = if ($Prerelease) { "Sonic 4 Recomp $Tag" } else { "Sonic 4 Recomp $Tag" }
}
if (-not $NotesFile) {
    $NotesFile = Join-Path $env:TEMP "sonic4-release-notes-$Version.txt"
    @(
        "Windows: ``$ZipName``",
        "",
        "SHA-256 is in ``SHA256SUMS.txt`` (GNU format, two spaces).",
        "This package contains no game files and no keys."
    ) | Set-Content -Path $NotesFile -Encoding utf8
}

$repo = "GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled"
$ghArgs = @(
    "release", "create", $Tag,
    "--repo", $repo,
    "--title", $Title,
    "--notes-file", $NotesFile,
    "--verify-tag"
)
if ($Prerelease) { $ghArgs += "--prerelease" }
& gh @ghArgs
if ($LASTEXITCODE -ne 0) { throw "gh release create failed" }

& gh release upload $Tag $ZipPath $SumsPath --repo $repo --clobber
if ($LASTEXITCODE -ne 0) { throw "gh release upload failed" }

Write-Host "Published $Tag ($ZipName)" -ForegroundColor Green
if ($TagIsPrerelease) {
    Write-Host "Marked as a prerelease because the version is experimental." -ForegroundColor Yellow
}
