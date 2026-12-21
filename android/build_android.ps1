<#
.SYNOPSIS
  Builds the Sonic 4 Recomp Android APK (arm64-v8a) from source.

.DESCRIPTION
  1. PPU/SPU AOT from YOUR decrypted EBOOT ELF (runtime/windows/build_runtime.ps1 -AotOnly),
     unless -AotJson points to an earlier run.
  2. SDL2 (shared) and glslang (static) for Android from their source trees.
  3. libmain.so from runtime/android/ps3-native (CMake + Ninja + NDK clang).
  4. libsonic4prep.so from android/prepffi (Rust staticlib + JNI glue).
  5. Gradle assembleRelease. The APK is signed only when SONIC4_KEYSTORE,
     SONIC4_KEYSTORE_PASSWORD, SONIC4_KEY_ALIAS and SONIC4_KEY_PASSWORD are set.

  Tested with NDK 28.2.13676358, SDL2 2.32.8, glslang 291d839 (ENABLE_OPT=OFF),
  CMake 4.x, Ninja, Rust stable + aarch64-linux-android, JDK 21, Gradle 8.11.1.

.EXAMPLE
  ./android/build_android.ps1 -Elf D:\sonic4\EBOOT.elf -AndroidSdk D:\Android\Sdk `
      -Sdl2Source D:\src\SDL2-2.32.8 -GlslangSource D:\src\glslang
#>
param(
    [string]$Elf,
    [string]$AotJson,
    [Parameter(Mandatory = $true)][string]$AndroidSdk,
    [string]$NdkVersion = '28.2.13676358',
    [Parameter(Mandatory = $true)][string]$Sdl2Source,
    [Parameter(Mandatory = $true)][string]$GlslangSource,
    [string]$BuildDir,
    [string]$CMake = 'cmake',
    [string]$Ninja = 'ninja',
    [string]$Python = 'python',
    [string]$Gradle,
    [string]$JavaHome = $env:JAVA_HOME,
    [int]$Jobs = 0
)
$ErrorActionPreference = 'Stop'
$Here = Split-Path -Parent $MyInvocation.MyCommand.Path
$Repo = (Resolve-Path (Join-Path $Here '..')).Path
if (-not $BuildDir) { $BuildDir = Join-Path $Repo 'build\android' }
$BuildDir = [IO.Path]::GetFullPath($BuildDir)
New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null
$Ndk = Join-Path $AndroidSdk "ndk\$NdkVersion"
if (-not (Test-Path (Join-Path $Ndk 'build\cmake\android.toolchain.cmake'))) { throw "NDK $NdkVersion not found in $AndroidSdk" }
$NdkBin = Join-Path $Ndk 'toolchains\llvm\prebuilt\windows-x86_64\bin'
function Fwd([string]$p) { $p -replace '\\', '/' }
function Run([string]$what, [scriptblock]$cmd) {
    & $cmd
    if ($LASTEXITCODE -ne 0) { throw "$what failed ($LASTEXITCODE)" }
}
$par = if ($Jobs -gt 0) { @('--parallel', "$Jobs") } else { @() }

# 1. AOT -----------------------------------------------------------------------
if (-not $AotJson) {
    if (-not $Elf) { throw 'Pass -Elf (decrypted EBOOT) or -AotJson' }
    & (Join-Path $Repo 'runtime\windows\build_runtime.ps1') -Elf $Elf -Python $Python -AotOnly
    $AotJson = Join-Path $Repo 'build\win-runtime\aot.json'
}
$Aot = Get-Content $AotJson -Raw | ConvertFrom-Json

# CMake 4 re-reads the NDK toolchain and can fall back to the host system; pin Android first.
$Toolchain = Join-Path $BuildDir 'android-arm64.toolchain.cmake'
@"
set(CMAKE_SYSTEM_NAME Android)
set(CMAKE_SYSTEM_VERSION 28)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(CMAKE_ANDROID_ARCH_ABI arm64-v8a)
set(CMAKE_ANDROID_NDK "$(Fwd $Ndk)")
set(ANDROID_ABI arm64-v8a)
set(ANDROID_PLATFORM android-28)
set(ANDROID_STL c++_static)
include("$(Fwd $Ndk)/build/cmake/android.toolchain.cmake")
"@ | Set-Content -Path $Toolchain -Encoding ASCII
# On a Windows host CMake also leaves WIN32 set; projects would pick Win32 sources.
$ProjectInclude = Join-Path $BuildDir 'android-not-win32.cmake'
"if(ANDROID)`n    set(WIN32 0)`n    set(UNIX 1)`nendif()" | Set-Content -Path $ProjectInclude -Encoding ASCII
$common = @('-G', 'Ninja', "-DCMAKE_MAKE_PROGRAM=$(Fwd (Get-Command $Ninja).Source)",
    "-DCMAKE_TOOLCHAIN_FILE=$(Fwd $Toolchain)", "-DCMAKE_PROJECT_INCLUDE=$(Fwd $ProjectInclude)",
    '-DCMAKE_BUILD_TYPE=Release')

# 2. SDL2 + glslang -----------------------------------------------------------------
$Sdl2Install = Join-Path $BuildDir 'sdl2-install'
if (-not (Test-Path (Join-Path $Sdl2Install 'lib\cmake\SDL2'))) {
    Run 'SDL2 configure' { & $CMake -S $Sdl2Source -B (Join-Path $BuildDir 'sdl2') @common `
        "-DCMAKE_INSTALL_PREFIX=$(Fwd $Sdl2Install)" -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TEST=OFF }
    Run 'SDL2 build' { & $CMake --build (Join-Path $BuildDir 'sdl2') --target install @par }
}
$GlslangInstall = Join-Path $BuildDir 'glslang-install'
if (-not (Test-Path (Join-Path $GlslangInstall 'lib\cmake\glslang'))) {
    Run 'glslang configure' { & $CMake -S $GlslangSource -B (Join-Path $BuildDir 'glslang') @common `
        "-DCMAKE_INSTALL_PREFIX=$(Fwd $GlslangInstall)" -DENABLE_OPT=OFF -DENABLE_GLSLANG_BINARIES=OFF `
        -DGLSLANG_TESTS=OFF -DBUILD_EXTERNAL=OFF -DENABLE_GLSLANG_JS=OFF -DENABLE_PCH=OFF -DGLSLANG_ENABLE_INSTALL=ON }
    Run 'glslang build' { & $CMake --build (Join-Path $BuildDir 'glslang') --target install @par }
}

# 3. libmain.so ----------------------------------------------------------------------
$MainBuild = Join-Path $BuildDir 'native'
Run 'libmain configure' { & $CMake -S (Join-Path $Repo 'runtime\android\ps3-native') -B $MainBuild @common `
    '-DPS3RECOMP_FIBER_BACKEND=aarch64' '-DPS3RECOMP_RSX_VULKAN=ON' '-DPS3RECOMP_BUILD_TESTS=OFF' `
    '-DPS3RECOMP_ATRAC_LGPL=OFF' `
    "-DPS3RECOMP_VULKAN_INCLUDE_DIR=$(Fwd (Join-Path $Ndk 'toolchains\llvm\prebuilt\windows-x86_64\sysroot\usr\include'))" `
    "-DSDL2_DIR=$(Fwd (Join-Path $Sdl2Install 'lib\cmake\SDL2'))" `
    "-Dglslang_DIR=$(Fwd (Join-Path $GlslangInstall 'lib\cmake\glslang'))" `
    "-DPS3_NATIVE_RECOMP_DIR=$(Fwd $Aot.boot)" "-DPS3_NATIVE_SPU_DIR=$(Fwd $Aot.spu)" }
Run 'libmain build' { & $CMake --build $MainBuild --target ps3-native-module @par }

# 4. libsonic4prep.so -------------------------------------------------------------------
$Ffi = Join-Path $Here 'prepffi'
$env:CARGO_TARGET_AARCH64_LINUX_ANDROID_LINKER = Join-Path $NdkBin 'aarch64-linux-android29-clang.cmd'
# ring/cc look for aarch64-linux-android-clang. NDK 28 only ships API-level wrappers.
$env:CC_aarch64_linux_android = Join-Path $NdkBin 'aarch64-linux-android29-clang.cmd'
$env:AR_aarch64_linux_android = Join-Path $NdkBin 'llvm-ar.exe'
Push-Location $Ffi
try { Run 'prepffi cargo build' { cargo build --release --locked --target aarch64-linux-android } } finally { Pop-Location }
$PrepSo = Join-Path $BuildDir 'libsonic4prep.so'
Run 'libsonic4prep link' { & (Join-Path $NdkBin 'clang.exe') --target=aarch64-linux-android29 -shared -fPIC -O2 -Wall `
    -o $PrepSo (Join-Path $Ffi 'jni\sonic4prep_jni.c') (Join-Path $Ffi 'target\aarch64-linux-android\release\libsonic4prep_ffi.a') `
    '-Wl,--gc-sections' '-Wl,--exclude-libs,ALL' '-Wl,-z,max-page-size=16384' '-Wl,--build-id=none' -ldl -llog -lm }

# 5. APK -------------------------------------------------------------------------------------
$Jni = Join-Path $BuildDir 'jniLibs\arm64-v8a'
New-Item -ItemType Directory -Force -Path $Jni | Out-Null
$Strip = Join-Path $NdkBin 'llvm-strip.exe'
Run 'strip libmain' { & $Strip --strip-debug -o (Join-Path $Jni 'libmain.so') (Join-Path $MainBuild 'libmain.so') }
Run 'strip SDL2' { & $Strip --strip-unneeded -o (Join-Path $Jni 'libSDL2.so') (Join-Path $Sdl2Install 'lib\libSDL2.so') }
Run 'strip prep' { & $Strip --strip-unneeded -o (Join-Path $Jni 'libsonic4prep.so') $PrepSo }

if ($JavaHome) { $env:JAVA_HOME = $JavaHome }
"sdk.dir=$((Fwd $AndroidSdk) -replace ':', '\:')" | Set-Content -Path (Join-Path $Here 'local.properties') -Encoding ASCII
if (-not $Gradle) { $Gradle = Join-Path $Here 'gradlew.bat' }
Push-Location $Here
try { Run 'gradle assembleRelease' { & $Gradle --no-daemon -q assembleRelease "-Psonic4.jniLibs=$(Fwd (Join-Path $BuildDir 'jniLibs'))" } } finally { Pop-Location }

$Version = (Select-String -Path (Join-Path $Here 'app\build.gradle') -Pattern 'versionName "([^"]+)"').Matches[0].Groups[1].Value
$ApkDir = Join-Path $Here 'app\build\outputs\apk\release'
$Signed = Join-Path $ApkDir 'app-release.apk'
$Dist = Join-Path $Repo 'build\dist'
New-Item -ItemType Directory -Force -Path $Dist | Out-Null
if (Test-Path $Signed) {
    $Out = Join-Path $Dist "Sonic4Recomp_Android_ARM64_v$Version.apk"
    Copy-Item $Signed $Out -Force
} else {
    $Out = Join-Path $Dist "Sonic4Recomp_Android_ARM64_v$Version-unsigned.apk"
    Copy-Item (Join-Path $ApkDir 'app-release-unsigned.apk') $Out -Force
    Write-Warning 'APK is unsigned (SONIC4_KEYSTORE not set)'
}
Run 'security scan' { & $Python (Join-Path $Repo 'tools\security\scan_release.py') --archive $Out }
Write-Host "== APK: $Out"
Write-Host "   sha256 $((Get-FileHash -Algorithm SHA256 $Out).Hash.ToLowerInvariant())"
