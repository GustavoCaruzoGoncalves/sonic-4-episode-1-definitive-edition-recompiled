param(
    [string]$Ps3SdkRoot,
    [string]$CMakeExe = 'C:\Program Files\CMake\bin\cmake.exe',
    [string]$HostCxx,
    [string]$PythonExe,
    [string]$OutputRoot
)

$ErrorActionPreference = 'Stop'
$fixtureRoot = [System.IO.Path]::GetFullPath($PSScriptRoot)
$repoRoot = [System.IO.Path]::GetFullPath((Join-Path $fixtureRoot '..\..\..'))
$workspaceRoot = [System.IO.Path]::GetFullPath((Join-Path $repoRoot '..\..\..'))

function Assert-InWorkspace([string]$Path, [string]$Label) {
    $full = [System.IO.Path]::GetFullPath($Path)
    $prefix = [System.IO.Path]::GetFullPath($workspaceRoot).TrimEnd('\') + '\'
    if (-not $full.StartsWith($prefix, [System.StringComparison]::OrdinalIgnoreCase)) {
        throw "$Label must remain under the authorized workspace: $full"
    }
    return $full
}

if (-not $Ps3SdkRoot) {
    $Ps3SdkRoot = Join-Path $workspaceRoot 'tools\ps3dk-v0.30.0\ps3-sdk-v0.30.0-windows-x86_64'
}
if (-not $HostCxx) {
    $HostCxx = Join-Path $workspaceRoot 'tools\llvm-mingw\llvm-mingw-20261117-ucrt-x86_64\bin\clang++.exe'
}
if (-not $PythonExe) {
    $PythonExe = Join-Path $workspaceRoot 'tools\llvm-mingw\llvm-mingw-20261117-ucrt-x86_64\python\bin\python3.exe'
}

$Ps3SdkRoot = Assert-InWorkspace $Ps3SdkRoot 'PS3 SDK root'
$HostCxx = [System.IO.Path]::GetFullPath($HostCxx)
$PythonExe = [System.IO.Path]::GetFullPath($PythonExe)
$CMakeExe = [System.IO.Path]::GetFullPath($CMakeExe)
foreach ($required in @($CMakeExe, $HostCxx, $PythonExe)) {
    if (-not (Test-Path -LiteralPath $required -PathType Leaf)) { throw "Required tool missing: $required" }
}

$stamp = [DateTime]::UtcNow.ToString('yyyyMMdd_HHmmss_fff')
if (-not $OutputRoot) {
    $OutputRoot = Join-Path $repoRoot "build_codex\ppu-compiler-corpus_runs\$stamp"
}
$OutputRoot = Assert-InWorkspace $OutputRoot 'Output root'
if (Test-Path -LiteralPath $OutputRoot) { throw "Output root already exists; choose a new path to preserve prior artifacts: $OutputRoot" }
New-Item -ItemType Directory -Force -Path $OutputRoot | Out-Null

$ppuBin = Join-Path $Ps3SdkRoot 'ppu\bin'
$makeBin = Join-Path $Ps3SdkRoot 'make\bin'
$gcc = Join-Path $ppuBin 'powerpc64-ps3-elf-gcc.exe'
$readelf = Join-Path $ppuBin 'powerpc64-ps3-elf-readelf.exe'
$objdump = Join-Path $ppuBin 'powerpc64-ps3-elf-objdump.exe'
$toolchain = Join-Path $Ps3SdkRoot 'cmake\ps3-ppu-toolchain.cmake'
$makeSource = Join-Path $makeBin 'make.exe'
$runBuildTools = Join-Path $OutputRoot 'build-tools'
New-Item -ItemType Directory -Force -Path $runBuildTools | Out-Null
$make = Join-Path $runBuildTools 'mingw32-make.exe'
Copy-Item -LiteralPath $makeSource -Destination $make

$clangBin = Split-Path -Parent $HostCxx
$pythonBin = Split-Path -Parent $PythonExe
$cmakeBin = Split-Path -Parent $CMakeExe
$env:PS3DEV = $Ps3SdkRoot
$env:PS3DK = $Ps3SdkRoot
# Keep compiler and build-tool discovery inside the authorized workspace.
$env:PATH = "$runBuildTools;$makeBin;$ppuBin;$clangBin;$pythonBin;$cmakeBin;C:\Windows\System32;C:\Windows"

$buildRoot = Join-Path $OutputRoot 'ppu-build'
$analysisRoot = Join-Path $OutputRoot 'analysis'
$configureArgs = @(
    '-S', $fixtureRoot,
    '-B', $buildRoot,
    '-G', 'MinGW Makefiles',
    "-DCMAKE_TOOLCHAIN_FILE=$toolchain",
    "-DCMAKE_C_COMPILER:FILEPATH=$gcc",
    "-DCMAKE_MAKE_PROGRAM:FILEPATH=$make",
    '-DCMAKE_BUILD_TYPE=Debug'
)
Write-Host "+ $CMakeExe $($configureArgs -join ' ')"
& $CMakeExe @configureArgs
if ($LASTEXITCODE -ne 0) { throw "CMake configure failed with exit code $LASTEXITCODE" }
& $CMakeExe --build $buildRoot --parallel 4
if ($LASTEXITCODE -ne 0) { throw "PPU corpus build failed with exit code $LASTEXITCODE" }

$recomp = Join-Path $repoRoot 'external\ps3recomp'
$upstreamTools = Join-Path $recomp 'tools'
$ppuRuntime = Join-Path $recomp 'runtime\ppu'
$loaderScript = Join-Path $upstreamTools 'ppu_loader.py'
$lifterScript = Join-Path $upstreamTools 'ppu_lifter.py'
$abiScript = Join-Path $upstreamTools 'dwarf_abi.py'
$imagePacker = Join-Path $fixtureRoot 'pack_guest_image.py'
$harness = Join-Path $fixtureRoot 'runtime_harness.cpp'
$expectedCounts = @{ ppu_corpus_control = 12; ppu_corpus_float = 5; ppu_corpus_vmx = 4; ppu_corpus_jumptable = 10 }
$results = @()

foreach ($name in @('ppu_corpus_control', 'ppu_corpus_float', 'ppu_corpus_vmx', 'ppu_corpus_jumptable')) {
    $elf = Join-Path $buildRoot "$name.elf"
    if (-not (Test-Path -LiteralPath $elf -PathType Leaf)) { throw "Compiler output missing: $elf" }
    $case = Join-Path $analysisRoot $name
    $loaderOut = Join-Path $case 'loader'
    $liftOut = Join-Path $case 'lift'
    New-Item -ItemType Directory -Force -Path $case | Out-Null

    Write-Host "=== PPU loader: $name ==="
    & $PythonExe $loaderScript $elf --output $loaderOut
    if ($LASTEXITCODE -ne 0) { throw "PPU loader failed for $name with exit code $LASTEXITCODE" }
    $functionsFile = Join-Path $loaderOut "$name.functions.json"
    $importsFile = Join-Path $loaderOut "$name.imports.json"
    $loaderFile = Join-Path $loaderOut "$name.loader.json"
    $imageFile = Join-Path $loaderOut "$name.image.json"
    $functions = @(Get-Content -LiteralPath $functionsFile -Raw | ConvertFrom-Json)
    $imports = @(Get-Content -LiteralPath $importsFile -Raw | ConvertFrom-Json)
    if ($functions.Count -ne $expectedCounts[$name]) {
        throw "${name}: expected $($expectedCounts[$name]) OPD functions, found $($functions.Count)"
    }
    if ($imports.Count -ne 0) { throw "${name}: expected no firmware imports, found $($imports.Count)" }

    Write-Host "=== PPU lifter: $name ==="
    $lifterOutput = & $PythonExe $lifterScript $elf --functions $functionsFile --hle-stubs $importsFile --single-file --jobs 1 --output $liftOut 2>&1
    $lifterOutput | Set-Content -LiteralPath (Join-Path $case 'lifter.log') -Encoding utf8
    $lifterOutput | ForEach-Object { Write-Host $_ }
    if ($LASTEXITCODE -ne 0) { throw "PPU lifter failed for $name with exit code $LASTEXITCODE" }
    $lifterText = $lifterOutput -join "`n"
    $liftedCountMatch = [regex]::Match($lifterText, 'Lifting\s+(\d+)\s+functions')
    if (-not $liftedCountMatch.Success) { throw "Could not capture lifted function count for $name" }
    $boundaryGroundTruthMatch = $null
    if ($name -eq 'ppu_corpus_jumptable') {
        $liftHeader = Join-Path $liftOut 'ppu_recomp.h'
        $liftedStarts = @([regex]::Matches(
            (Get-Content -LiteralPath $liftHeader -Raw), '(?m)^void func_([0-9A-F]{8})\('
        ) | ForEach-Object { $_.Groups[1].Value })
        $opdStarts = @($functions | ForEach-Object {
            [Convert]::ToUInt64(($_.start -replace '^0x', ''), 16).ToString('X8')
        })
        $boundaryGroundTruthMatch = (
            [int]$liftedCountMatch.Groups[1].Value -eq $functions.Count -and
            $liftedStarts.Count -eq $functions.Count -and
            (($liftedStarts | Sort-Object) -join ',') -eq (($opdStarts | Sort-Object) -join ',')
        )
        if (-not $boundaryGroundTruthMatch) {
            throw "Dense-switch lifted entries do not exactly match the $($functions.Count) OPD/DWARF starts"
        }
    }
    $boundaryRecovery = @($lifterOutput | Where-Object { "$_" -match 'Boundary recovery:' })
    $jumpTableMatch = [regex]::Match($lifterText, 'jump tables:\s*(\d+) dispatchers,\s*(\d+) case targets,\s*(\d+) kept internal,\s*\+(\d+) case funcs')
    $boundaryRecoveryText = if ($boundaryRecovery.Count) { $boundaryRecovery -join '; ' } else { $null }
    $jumpTableInfo = $null
    if ($jumpTableMatch.Success) {
        $jumpTableInfo = [pscustomobject]@{
            dispatchers = [int]$jumpTableMatch.Groups[1].Value
            case_targets = [int]$jumpTableMatch.Groups[2].Value
            kept_internal = [int]$jumpTableMatch.Groups[3].Value
            added_case_functions = [int]$jumpTableMatch.Groups[4].Value
        }
    }

    $abiFile = Join-Path $case 'dwarf_abi.json'
    & $PythonExe $abiScript $elf --json --output $abiFile
    if ($LASTEXITCODE -ne 0) { throw "DWARF ABI extraction failed for $name with exit code $LASTEXITCODE" }
    $liftSource = Join-Path $liftOut 'ppu_recomp.c'
    $hostExe = Join-Path $liftOut 'ppu_recomp_fixture.exe'
    $hostArgs = @(
        '-std=c++20', '-O0', '-DPPU_NO_INLINE_LOADS', '-DPPU_NO_INLINE_STORES', '-x', 'c++',
        '-I', $liftOut, '-I', $ppuRuntime,
        $liftSource, $harness, '-o', $hostExe
    )
    & $HostCxx @hostArgs
    if ($LASTEXITCODE -ne 0) { throw "Host compile/link failed for $name with exit code $LASTEXITCODE" }

    $packedImage = Join-Path $case 'guest_image.bin'
    & $PythonExe $imagePacker --elf $elf --image-json $imageFile --output $packedImage
    if ($LASTEXITCODE -ne 0) { throw "Guest image pack failed for $name with exit code $LASTEXITCODE" }
    $loaderMetadata = Get-Content -LiteralPath $loaderFile -Raw | ConvertFrom-Json
    & $hostExe $packedImage $loaderMetadata.entry_code $loaderMetadata.entry_toc
    if ($LASTEXITCODE -ne 0) { throw "Lifted execution failed for $name with exit code $LASTEXITCODE" }

    $header = (& $readelf -h $elf) -join "`n"
    $sections = (& $readelf -S $elf) -join "`n"
    $disassembly = (& $objdump -d $elf) -join "`n"
    if ($header -notmatch 'ELF64' -or $header -notmatch 'big endian' -or $header -notmatch 'PowerPC64') {
        throw "${name}: output is not ELF64 big-endian PowerPC64"
    }
    if ($sections -notmatch '\.debug_info' -or $sections -notmatch '\.opd' -or $sections -notmatch '\.bss') {
        throw "${name}: expected DWARF, OPD, and BSS sections were not all present"
    }
    if ($name -eq 'ppu_corpus_control' -and $disassembly -notmatch '\bbctrl\b') {
        throw 'control fixture did not emit the expected indirect-call instruction'
    }
    if ($name -eq 'ppu_corpus_float' -and ($disassembly -notmatch '\bfadds?\b' -or $disassembly -notmatch '\bfmuls?\b' -or $disassembly -notmatch '\bfcmp[a-z]*\b')) {
        throw 'floating fixture did not emit expected arithmetic and comparison instructions'
    }
    if ($name -eq 'ppu_corpus_vmx' -and ($disassembly -notmatch '\bvadduwm\b' -or $disassembly -notmatch '\bvxor\b' -or $disassembly -notmatch '\bvsel\b')) {
        throw 'VMX fixture did not emit the expected add/xor/select instructions'
    }
    if ($name -eq 'ppu_corpus_jumptable' -and $disassembly -notmatch '\bbctr\b') {
        throw 'optimized dense-switch fixture did not emit a CTR branch table'
    }
    $results += [pscustomobject]@{
        name = $name
        elf = [System.IO.Path]::GetFileName($elf)
        elf_sha256 = (Get-FileHash -LiteralPath $elf -Algorithm SHA256).Hash.ToLowerInvariant()
        elf_bytes = (Get-Item -LiteralPath $elf).Length
        function_count = $functions.Count
        lifted_function_count = [int]$liftedCountMatch.Groups[1].Value
        boundary_ground_truth_match = $boundaryGroundTruthMatch
        boundary_recovery = $boundaryRecoveryText
        jump_tables = $jumpTableInfo
        import_count = $imports.Count
        has_dwarf_debug_info = $true
        has_opd = $true
        dwarf_abi_report = 'dwarf_abi.json'
        verified_instruction_markers = @{
            indirect_call = ($name -eq 'ppu_corpus_control' -and $disassembly -match '\bbctrl\b')
            floating_point = ($name -eq 'ppu_corpus_float' -and $disassembly -match '\bfadds?\b' -and $disassembly -match '\bfmuls?\b' -and $disassembly -match '\bfcmp[a-z]*\b')
            vmx_add_xor_select = ($name -eq 'ppu_corpus_vmx' -and $disassembly -match '\bvadduwm\b' -and $disassembly -match '\bvxor\b' -and $disassembly -match '\bvsel\b')
            ctr_jump_table = ($name -eq 'ppu_corpus_jumptable' -and $disassembly -match '\bbctr\b')
        }
        host_executable_sha256 = (Get-FileHash -LiteralPath $hostExe -Algorithm SHA256).Hash.ToLowerInvariant()
        lifted_main_exit_code = 0
    }
}

$lock = Get-Content -LiteralPath (Join-Path $repoRoot 'deps.lock.json') -Raw | ConvertFrom-Json
$manifest = [pscustomobject]@{
    generated_utc = [DateTime]::UtcNow.ToString('o')
    workspace = $workspaceRoot
    output_root = $OutputRoot
    ps3recomp_pin = $lock.ps3recomp.commit
    toolchain = [pscustomobject]@{
        package = 'PS3DK v0.30.0 Windows x86_64'
        gcc = ((& $gcc --version | Select-Object -First 1) -join '').Trim()
        target = ((& $gcc -dumpmachine | Select-Object -First 1) -join '').Trim()
        readelf = ((& $readelf --version | Select-Object -First 1) -join '').Trim()
        objdump = ((& $objdump --version | Select-Object -First 1) -join '').Trim()
        gcc_sha256 = (Get-FileHash -LiteralPath $gcc -Algorithm SHA256).Hash.ToLowerInvariant()
    }
    host_tools = [pscustomobject]@{
        cmake = ((& $CMakeExe --version | Select-Object -First 1) -join '').Trim()
        python = ((& $PythonExe --version 2>&1 | Select-Object -First 1) -join '').Trim()
        cxx = ((& $HostCxx --version | Select-Object -First 1) -join '').Trim()
    }
    compile_flags = @('-mcpu=cell', '-mhard-float', '-O0', '-O2 (dense-switch target)', '-g3', '-gdwarf-3', '-fno-inline', '-fno-omit-frame-pointer', '-ffreestanding', '-fno-builtin', '-nostdlib', '-Wl,-e,main')
    source_files = @('CMakeLists.txt', 'build_and_validate.ps1', 'pack_guest_image.py', 'runtime_harness.cpp', 'src/control.c', 'src/floating.c', 'src/vmx.c', 'src/jump_table.c') | ForEach-Object {
        [pscustomobject]@{ path = $_; sha256 = (Get-FileHash -LiteralPath (Join-Path $fixtureRoot $_) -Algorithm SHA256).Hash.ToLowerInvariant() }
    }
    results = $results
}
$manifestPath = Join-Path $OutputRoot 'manifest.json'
[System.IO.File]::WriteAllText($manifestPath, ($manifest | ConvertTo-Json -Depth 8), [System.Text.UTF8Encoding]::new($false))
Write-Host "PASS: compiler -> ELF -> loader -> lifter -> host compile -> lifted execution"
Write-Host "Manifest: $manifestPath"
