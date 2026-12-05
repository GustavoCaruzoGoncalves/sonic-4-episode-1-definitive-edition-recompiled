<#
.SYNOPSIS
  Checks that a release tag matches launcher/Cargo.toml and is a semantic version.

.DESCRIPTION
  Accepts v1.2.0 and 1.2.0. Rejects git hashes and timestamps.
  Prints PRERELEASE=yes when the version has a prerelease identifier.
#>
param(
    [Parameter(Mandatory = $true)][string]$Tag,
    [string]$CargoToml = ""
)

$ErrorActionPreference = "Stop"
if (-not $CargoToml) {
    $CargoToml = Join-Path (Split-Path -Parent $PSScriptRoot) "Cargo.toml"
}

$raw = $Tag.Trim()
if ($raw -match '^\d{8,14}$' -or $raw -match '^\d{4}-\d{2}-\d{2}') {
    throw "Tag looks like a timestamp, not a version: $raw"
}
if ($raw -match '^[0-9a-fA-F]{7,40}$' -and $raw -notmatch '\.') {
    throw "Tag looks like a git hash, not a version: $raw"
}

$version = $raw -replace '^[vV]', ''
if ($version -notmatch '^(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)(?:-[0-9A-Za-z.-]+)?(?:\+[0-9A-Za-z.-]+)?$') {
    throw "Tag is not semantic version: $raw"
}

$cargo = (Select-String -Path $CargoToml -Pattern '^version\s*=\s*"([^"]+)"' | Select-Object -First 1).Matches[0].Groups[1].Value
$core = ($version -split '\+', 2)[0]
if ($core -ne $cargo) {
    throw "Tag $core does not match launcher Cargo.toml version $cargo"
}

$prerelease = $core -match '-'
Write-Output "VERSION=$core"
Write-Output ("PRERELEASE=" + $(if ($prerelease) { "yes" } else { "no" }))
