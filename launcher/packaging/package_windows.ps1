<#
.SYNOPSIS
  Builds the portable Windows release ZIP of Sonic 4 Recomp.

.DESCRIPTION
  Bundles Sonic4RecompLauncher.exe, the runtime built by
  runtime/windows/build_runtime.ps1, the install README and the licence
  notices. No game files, keys, RAP licences or third-party decryption tools
  are packaged; the result is scanned with tools/security/scan_release.py.

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File launcher\packaging\package_windows.ps1
#>
param(
    [string]$RuntimeExe = "",
    [string]$OutDir = "",
    [string]$Python = "python"
)

$ErrorActionPreference = "Stop"
$LauncherRoot = Split-Path -Parent $PSScriptRoot
$RepoRoot = Split-Path -Parent $LauncherRoot
if (-not $RuntimeExe) { $RuntimeExe = Join-Path $RepoRoot "build\win-runtime\out\ps3-native-module.exe" }
if (-not $OutDir) { $OutDir = Join-Path $RepoRoot "build\dist" }

$Version = (Select-String -Path (Join-Path $LauncherRoot "Cargo.toml") -Pattern '^version\s*=\s*"([^"]+)"' |
    Select-Object -First 1).Matches[0].Groups[1].Value
$PackageName = "Sonic4-Recompiled-Windows-x64-Portable-v$Version"
$Stage = Join-Path $OutDir $PackageName
$ZipPath = Join-Path $OutDir "$PackageName.zip"

if (-not (Test-Path $RuntimeExe)) {
    throw "Runtime not found: $RuntimeExe (build it with runtime\windows\build_runtime.ps1)"
}
$RuntimeSha = (Get-FileHash $RuntimeExe -Algorithm SHA256).Hash

Write-Host "=== Building Sonic4RecompLauncher v$Version (runtime $RuntimeSha) ===" -ForegroundColor Cyan
$env:SONIC4_RUNTIME_SHA256 = $RuntimeSha
Push-Location $LauncherRoot
try {
    cargo build --release --locked
    if ($LASTEXITCODE -ne 0) { throw "cargo build --release failed" }
} finally {
    Pop-Location
    Remove-Item Env:SONIC4_RUNTIME_SHA256 -ErrorAction SilentlyContinue
}
$TargetDir = if ($env:CARGO_TARGET_DIR) { $env:CARGO_TARGET_DIR } else { Join-Path $LauncherRoot "target" }
$LauncherExe = Join-Path $TargetDir "release\Sonic4RecompLauncher.exe"
if (-not (Test-Path $LauncherExe)) { throw "Release binary not found: $LauncherExe" }

Write-Host "=== Assembling $Stage ===" -ForegroundColor Cyan
if (Test-Path $Stage) { Remove-Item -Recurse -Force $Stage }
New-Item -ItemType Directory -Force (Join-Path $Stage "Runtime") | Out-Null
New-Item -ItemType Directory -Force (Join-Path $Stage "LICENSES") | Out-Null

Copy-Item $LauncherExe (Join-Path $Stage "Sonic4RecompLauncher.exe")
Copy-Item (Join-Path $RepoRoot "recomplauncher.json") (Join-Path $Stage "recomplauncher.json")
Copy-Item $RuntimeExe (Join-Path $Stage "Runtime\ps3-native-module.exe")

# OpenGL guest shaders import spirv-cross-c-shared.dll at process start.
# Without it beside the exe, Windows refuses to launch even before main.
$runtimeBytes = [System.IO.File]::ReadAllBytes($RuntimeExe)
$runtimeText = [System.Text.Encoding]::ASCII.GetString($runtimeBytes)
if ($runtimeText.Contains("spirv-cross-c-shared.dll")) {
    $dllCandidates = @(
        (Join-Path (Split-Path -Parent $RuntimeExe) "spirv-cross-c-shared.dll")
    )
    if ($env:VULKAN_SDK) {
        $dllCandidates += (Join-Path $env:VULKAN_SDK "Bin\spirv-cross-c-shared.dll")
    }
    $sdkRoot = Join-Path $RepoRoot "tools\vulkan-sdk"
    if (Test-Path $sdkRoot) {
        $dllCandidates += @(Get-ChildItem -Path $sdkRoot -Recurse -Filter "spirv-cross-c-shared.dll" -ErrorAction SilentlyContinue |
            Select-Object -ExpandProperty FullName)
    }
    $spirvDll = $dllCandidates | Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1
    if (-not $spirvDll) {
        throw "spirv-cross-c-shared.dll is required next to the OpenGL runtime and was not found."
    }
    Copy-Item $spirvDll (Join-Path $Stage "Runtime\spirv-cross-c-shared.dll")
    Write-Host "  Runtime DLL: $spirvDll"
}
Copy-Item (Join-Path $PSScriptRoot "README_INSTALL.txt") (Join-Path $Stage "README.txt")
Copy-Item (Join-Path $RepoRoot "LICENSE") (Join-Path $Stage "LICENSES\LICENSE.txt")
Copy-Item (Join-Path $RepoRoot "THIRD_PARTY_NOTICES.md") (Join-Path $Stage "LICENSES\THIRD_PARTY_NOTICES.md")
Copy-Item (Join-Path $RepoRoot "runtime\windows\ps3-native\LICENSE") (Join-Path $Stage "LICENSES\ps3-native.LICENSE.txt")
Copy-Item (Join-Path $RepoRoot "runtime\windows\ps3-native\external\ps3recomp\LICENSE") (Join-Path $Stage "LICENSES\ps3recomp.LICENSE.txt")
Copy-Item (Join-Path $RepoRoot "licenses\glslang-LICENSE.txt") (Join-Path $Stage "LICENSES\glslang.LICENSE.txt")
$spirvNotice = Join-Path $RepoRoot "licenses\spirv-cross-NOTICE.txt"
if (Test-Path $spirvNotice) {
    Copy-Item $spirvNotice (Join-Path $Stage "LICENSES\spirv-cross-NOTICE.txt")
}

$VersionJson = @"
{
  "schema": 1,
  "name": "Sonic4RecompLauncher",
  "version": "$Version",
  "platform": "windows-x64"
}
"@
[System.IO.File]::WriteAllText((Join-Path $Stage "version.json"), $VersionJson.Trim() + "`n")

if (Test-Path $ZipPath) { Remove-Item -Force $ZipPath }
Compress-Archive -Path (Join-Path $Stage "*") -DestinationPath $ZipPath -CompressionLevel Optimal

Write-Host "=== Security scan ===" -ForegroundColor Cyan
$Scanner = Join-Path $RepoRoot "tools\security\scan_release.py"
& $Python $Scanner --tree $Stage --archive $ZipPath --deep
if ($LASTEXITCODE -ne 0) { throw "Security scan failed for $ZipPath" }

$ZipHash = (Get-FileHash $ZipPath -Algorithm SHA256).Hash.ToLower()
$SumsPath = Join-Path $OutDir "SHA256SUMS.txt"
$ZipLeaf = Split-Path $ZipPath -Leaf
$SumLines = @("$ZipHash  $ZipLeaf")
$Apk = Get-ChildItem -Path $OutDir -Filter "Sonic4-Recompiled-Android-ARM64-v$Version.apk" -ErrorAction SilentlyContinue | Select-Object -First 1
if ($Apk) {
    $ApkHash = (Get-FileHash $Apk.FullName -Algorithm SHA256).Hash.ToLower()
    $SumLines += "$ApkHash  $($Apk.Name)"
}
[System.IO.File]::WriteAllText($SumsPath, (($SumLines -join "`n") + "`n"))

Write-Host ""
Write-Host "Package ready" -ForegroundColor Green
Write-Host "  ZIP:     $ZipPath"
Write-Host "  Sums:    $SumsPath"
Write-Host "  Size:    $([math]::Round((Get-Item $ZipPath).Length / 1MB, 2)) MB"
Write-Host "  SHA-256: $ZipHash"
Write-Host "  Runtime: $RuntimeSha"
