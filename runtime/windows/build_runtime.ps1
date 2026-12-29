<#
.SYNOPSIS
  Builds the Sonic 4 Recomp Windows runtime (ps3-native-module.exe) from source.

.DESCRIPTION
  The runtime contains code recompiled from the game executable, so it is built
  from YOUR decrypted EBOOT ELF (the launcher's "sonic4-prep eboot" command or a
  prepared install produces it). Nothing from the game is stored in this repo.

    1. PPU AOT   ps3-native "prepare" lifts the ELF, then the recorded startup
                 slice (sonic4/boot_selection.json, function addresses only)
                 selects the functions that are compiled in.
    2. SPU AOT   the CRI audio SPU image embedded in the ELF is lifted with
                 build_spu_workloads.py.
    3. Native    CMake + Ninja + clang-cl, Release, Vulkan RSX backend.

  Every generated file is checked against the hashes of the tested Alpha build,
  so a different ELF or toolchain drift fails loudly instead of producing an
  untested runtime.

.EXAMPLE
  ./runtime/windows/build_runtime.ps1 -Elf D:\sonic4\EBOOT.elf
  ./runtime/windows/build_runtime.ps1 -Elf D:\sonic4\EBOOT.elf -Toolchain D:\toolchains
#>
param(
    [Parameter(Mandatory = $true)][string]$Elf,
    [string]$BuildDir,
    # Optional folder with llvm\, cmake\, ninja.exe, vulkan-sdk\<ver>\, glslang-*-install\, SDL2-*\, python313\
    [string]$Toolchain,
    [string]$Python,
    [int]$Jobs = 0,
    # Stop after the PPU/SPU AOT steps (android/build_android.ps1 reuses them).
    [switch]$AotOnly
)
$ErrorActionPreference = 'Stop'
$Here = Split-Path -Parent $MyInvocation.MyCommand.Path
$Repo = (Resolve-Path (Join-Path $Here '..\..')).Path
$Native = Join-Path $Here 'ps3-native'
$Ps3recomp = Join-Path $Native 'external\ps3recomp'
$Expected = Get-Content (Join-Path $Here 'sonic4\expected_hashes.json') -Raw | ConvertFrom-Json
if (-not $BuildDir) { $BuildDir = Join-Path $Repo 'build\win-runtime' }
$BuildDir = [IO.Path]::GetFullPath($BuildDir)
New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null

function Find-Tool([string]$name, [string[]]$candidates) {
    foreach ($c in $candidates) { if ($c -and (Test-Path $c)) { return (Resolve-Path $c).Path } }
    $cmd = Get-Command $name -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    throw "Required tool not found: $name (install it, add it to PATH or pass -Toolchain)"
}
function First-Dir([string]$pattern) {
    if (-not $Toolchain) { return $null }
    $d = Get-ChildItem -Path (Join-Path $Toolchain $pattern) -Directory -ErrorAction SilentlyContinue | Sort-Object Name -Descending | Select-Object -First 1
    if ($d) { return $d.FullName } else { return $null }
}
function Sha([string]$path) { (Get-FileHash -Algorithm SHA256 -Path $path).Hash.ToLowerInvariant() }
function Check([string]$label, [string]$path, [string]$want) {
    $got = Sha $path
    if ($got -ne $want) { throw "$label does not match the tested Alpha build ($got != $want)" }
    Write-Host "  ok  $label"
}

$tc = if ($Toolchain) { (Resolve-Path $Toolchain).Path } else { $null }
$Python  = if ($Python) { $Python } else { Find-Tool 'python' @("$tc\python313\python.exe") }
if (-not $AotOnly) {
    $ClangCl = Find-Tool 'clang-cl' @("$tc\llvm\bin\clang-cl.exe")
    $LlvmBin = Split-Path -Parent $ClangCl
    $CMake   = Find-Tool 'cmake' @("$tc\cmake\bin\cmake.exe")
    $Ninja   = Find-Tool 'ninja' @("$tc\ninja.exe", "$tc\ninja\ninja.exe")
    $VulkanSdk = if ($env:VULKAN_SDK) { $env:VULKAN_SDK } else { First-Dir 'vulkan-sdk\*' }
    if (-not $VulkanSdk -or -not (Test-Path (Join-Path $VulkanSdk 'Include\vulkan\vulkan.h'))) {
        throw 'Vulkan SDK headers not found: set VULKAN_SDK or pass -Toolchain'
    }
    $Sdl2Source = if ($env:SDL2_SOURCE) { $env:SDL2_SOURCE } else { First-Dir 'SDL2-*' }
    if (-not $Sdl2Source -or -not (Test-Path (Join-Path $Sdl2Source 'include\SDL.h'))) {
        throw 'SDL 2 source tree not found (set SDL2_SOURCE): the controllers with motion sensors need it.'
    }
    $GlslangPrefix = if ($env:GLSLANG_INSTALL_DIR) { $env:GLSLANG_INSTALL_DIR } else { First-Dir 'glslang-*-install' }
    if (-not $GlslangPrefix -or -not (Test-Path (Join-Path $GlslangPrefix 'lib\cmake\glslang'))) {
        throw 'glslang install prefix not found: set GLSLANG_INSTALL_DIR (contains lib\cmake\glslang) or pass -Toolchain'
    }
}

Write-Host "== Sonic 4 Recomp runtime build"
Write-Host "   ELF        $Elf"
Write-Host "   build dir  $BuildDir"
Check 'EBOOT ELF (EU retail 1.00)' $Elf $Expected.elf_sha256

# 1. PPU AOT -----------------------------------------------------------------
Write-Host "== PPU AOT"
$PpuCache = Join-Path $BuildDir 'ppu-cache'
& $Python (Join-Path $Native 'src\ps3native\cli.py') prepare $Elf --cache $PpuCache | Out-Null
# "prepare" exits 3 by design: code generated, native build still pending.
if ($LASTEXITCODE -ne 0 -and $LASTEXITCODE -ne 3) { throw "ps3-native prepare failed ($LASTEXITCODE)" }
$Gen = Get-ChildItem $PpuCache -Directory | Where-Object { Test-Path (Join-Path $_.FullName 'ppu_recomp.c') } |
    Where-Object { (Get-Content (Join-Path $_.FullName 'receipt.json') -Raw | ConvertFrom-Json).key.input_sha256 -eq $Expected.elf_sha256 } |
    Select-Object -First 1
if (-not $Gen) { throw 'PPU generation output not found' }
foreach ($p in $Expected.ppu.PSObject.Properties) { Check "ppu/$($p.Name)" (Join-Path $Gen.FullName $p.Name) $p.Value }
$Selection = Join-Path $Here 'sonic4\boot_selection.json'
$env:PYTHONPATH = Join-Path $Native 'src'
& $Python -c @"
import json, sys
from ps3native.boot_subset import select_boot
s = json.load(open(sys.argv[2]))
select_boot(sys.argv[1], s['entry'], limit=len(s['selected']), seeds=s['selected'])
"@ $Gen.FullName $Selection
if ($LASTEXITCODE -ne 0) { throw 'PPU startup slice selection failed' }
$Boot = Join-Path $Gen.FullName 'boot'
foreach ($p in $Expected.boot.PSObject.Properties) { Check "boot/$($p.Name)" (Join-Path $Boot $p.Name) $p.Value }

# 2. SPU AOT -----------------------------------------------------------------
Write-Host "== SPU AOT"
$SpuDir = Join-Path $BuildDir 'spu'
New-Item -ItemType Directory -Force -Path $SpuDir | Out-Null
$CriElf = Join-Path $SpuDir 'cri_sr.elf'
$bytes = [IO.File]::ReadAllBytes((Resolve-Path $Elf).Path)
$img = New-Object byte[] $Expected.spu_image.size
[Array]::Copy($bytes, [int64]$Expected.spu_image.offset, $img, 0, $Expected.spu_image.size)
[IO.File]::WriteAllBytes($CriElf, $img)
Check 'CRI SPU image' $CriElf $Expected.spu_image.sha256
$SpuAot = Join-Path $SpuDir 'aot'
if (Test-Path $SpuAot) { Remove-Item -Recurse -Force $SpuAot }
& $Python (Join-Path $Ps3recomp 'tools\build_spu_workloads.py') --input $CriElf --lifted $SpuAot `
    --out (Join-Path $SpuAot 'spu_workloads.c') --register-fn cri_spu_register --constructor
if ($LASTEXITCODE -ne 0) { throw 'SPU lift failed' }
foreach ($p in $Expected.spu.PSObject.Properties) { Check "spu/$($p.Name)" (Join-Path $SpuAot $p.Name) $p.Value }
Set-Content -Path (Join-Path $BuildDir 'aot.json') -Encoding UTF8 -Value (@{ boot = $Boot; spu = $SpuAot } | ConvertTo-Json)
if ($AotOnly) {
    Write-Host "== AOT ready: $(Join-Path $BuildDir 'aot.json')"
    return
}

# 3. Native build --------------------------------------------------------------
Write-Host "== Native build"
$Native_Build = Join-Path $BuildDir 'native'
$env:VULKAN_SDK = $VulkanSdk
$rc = Join-Path $LlvmBin 'llvm-rc.exe'
$cfg = @(
    '-S', $Native, '-B', $Native_Build, '-G', 'Ninja',
    "-DCMAKE_MAKE_PROGRAM=$Ninja",
    '-DCMAKE_BUILD_TYPE=Release',
    "-DCMAKE_C_COMPILER=$ClangCl",
    "-DCMAKE_CXX_COMPILER=$ClangCl",
    "-DCMAKE_LINKER=$(Join-Path $LlvmBin 'lld-link.exe')",
    "-DCMAKE_AR=$(Join-Path $LlvmBin 'llvm-lib.exe')",
    "-DCMAKE_MT=$(Join-Path $LlvmBin 'llvm-mt.exe')",
    '-DPS3RECOMP_RSX_VULKAN=ON',
    # Desktop OpenGL 3.3 alongside Vulkan; runtime picks via PS3RECOMP_GRAPHICS_BACKEND.
    '-DPS3RECOMP_RSX_OPENGL=ON',
    # Sonic 4 never calls cellAtrac; the stub keeps the binary free of LGPL code.
    '-DPS3RECOMP_ATRAC_LGPL=OFF',
    '-DPS3RECOMP_FIBER_BACKEND=ucontext',
    '-DPS3RECOMP_BUILD_TESTS=OFF',
    "-DPS3RECOMP_VULKAN_INCLUDE_DIR=$(Join-Path $VulkanSdk 'Include')",
    "-Dglslang_DIR=$(Join-Path $GlslangPrefix 'lib\cmake\glslang')",
    "-DSONIC4_SDL2_SOURCE=$Sdl2Source",
    "-DPS3_NATIVE_RECOMP_DIR=$Boot",
    "-DPS3_NATIVE_SPU_DIR=$SpuAot"
)
if (Test-Path $rc) { $cfg += "-DCMAKE_RC_COMPILER=$rc" }
# CMake reads backslashes in cache values as escapes.
$cfg = $cfg | ForEach-Object { if ($_ -like '-D*') { $_ -replace '\\', '/' } else { $_ } }
& $CMake @cfg
if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed' }
$buildArgs = @('--build', $Native_Build, '--target', 'ps3-native-module')
if ($Jobs -gt 0) { $buildArgs += @('--parallel', "$Jobs") }
& $CMake @buildArgs
if ($LASTEXITCODE -ne 0) { throw 'Native build failed' }

$Out = Join-Path $BuildDir 'out'
New-Item -ItemType Directory -Force -Path $Out | Out-Null
Copy-Item (Join-Path $Native_Build 'ps3-native-module.exe') $Out -Force
$SpirvDll = Join-Path $VulkanSdk 'Bin\spirv-cross-c-shared.dll'
if (Test-Path $SpirvDll) {
    Copy-Item $SpirvDll $Out -Force
    Write-Host "   dll  $SpirvDll"
}
Write-Host "== Done: $(Join-Path $Out 'ps3-native-module.exe')"
Write-Host "   sha256 $(Sha (Join-Path $Out 'ps3-native-module.exe'))"
