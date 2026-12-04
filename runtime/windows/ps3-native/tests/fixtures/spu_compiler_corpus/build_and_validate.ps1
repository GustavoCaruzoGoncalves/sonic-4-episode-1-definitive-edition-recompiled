param(
    [string]$Ps3SdkRoot,
    [string]$HostCxx,
    [string]$PythonExe,
    [string]$OutputRoot
)

$ErrorActionPreference = 'Stop'
$fixtureRoot = [System.IO.Path]::GetFullPath($PSScriptRoot)
$repoRoot = [System.IO.Path]::GetFullPath((Join-Path $fixtureRoot '..\..\..'))
$workspaceRoot = [System.IO.Path]::GetFullPath((Join-Path $repoRoot '..\..\..'))
$upstreamRoot = Join-Path $repoRoot 'external\ps3recomp'
$toolsRoot = Join-Path $upstreamRoot 'tools'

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
foreach ($required in @($HostCxx, $PythonExe)) {
    if (-not (Test-Path -LiteralPath $required -PathType Leaf)) { throw "Required tool missing: $required" }
}

if (-not $OutputRoot) {
    $stamp = [DateTime]::UtcNow.ToString('yyyyMMdd_HHmmss_fff')
    $OutputRoot = Join-Path $repoRoot "build_codex\spu-compiler-corpus_runs\$stamp"
}
$OutputRoot = Assert-InWorkspace $OutputRoot 'Output root'
if (Test-Path -LiteralPath $OutputRoot) { throw "Output root already exists; choose a fresh path to preserve artifacts: $OutputRoot" }
New-Item -ItemType Directory -Force -Path $OutputRoot | Out-Null

$spuBin = Join-Path $Ps3SdkRoot 'spu\bin'
$gcc = Join-Path $spuBin 'spu-elf-gcc.exe'
$readelf = Join-Path $spuBin 'spu-elf-readelf.exe'
$objdump = Join-Path $spuBin 'spu-elf-objdump.exe'
$nm = Join-Path $spuBin 'spu-elf-nm.exe'
foreach ($required in @($gcc, $readelf, $objdump, $nm)) {
    if (-not (Test-Path -LiteralPath $required -PathType Leaf)) { throw "PS3DK SPU tool missing: $required" }
}

$hostBin = Split-Path -Parent $HostCxx
$pythonBin = Split-Path -Parent $PythonExe
$env:PS3DK = $Ps3SdkRoot
$env:PS3DEV = $Ps3SdkRoot
$env:PATH = "$spuBin;$hostBin;$pythonBin;C:\Windows\System32;C:\Windows"

$elf = Join-Path $OutputRoot 'spu_compiler_corpus.elf'
$buildLog = Join-Path $OutputRoot 'spu_compile.log'
$compileArgs = @(
    '-O0', '-g3', '-gdwarf-3', '-ffreestanding', '-fno-builtin',
    '-fno-optimize-sibling-calls', '-nostdlib', '-Wl,-e,main',
    (Join-Path $fixtureRoot 'kernel.c'), '-o', $elf
)
Write-Host "+ $gcc $($compileArgs -join ' ')"
$compileOutput = & $gcc @compileArgs 2>&1
$compileOutput | Set-Content -LiteralPath $buildLog -Encoding utf8
$compileOutput | ForEach-Object { Write-Host $_ }
if ($LASTEXITCODE -ne 0) { throw "SPU compile failed with exit code $LASTEXITCODE; see $buildLog" }

$header = (& $readelf -h $elf) -join "`n"
$segments = (& $readelf -l $elf) -join "`n"
$sections = (& $readelf -S $elf) -join "`n"
$disassembly = (& $objdump -d $elf) -join "`n"
if ($header -notmatch 'ELF32' -or $header -notmatch 'big endian' -or $header -notmatch 'Machine:\s+SPU') {
    throw 'Compiler output is not an ELF32 big-endian SPU image'
}
if ($sections -notmatch '\.debug_info' -or $sections -notmatch '\.bss') {
    throw 'Compiler output is missing expected DWARF or BSS sections'
}
foreach ($mnemonic in @('lqd', 'stqd', 'shufb', 'brsl', 'brz')) {
    if ($disassembly -notmatch "\b$mnemonic\b") { throw "SPU output did not contain expected $mnemonic instruction" }
}
[System.IO.File]::WriteAllText((Join-Path $OutputRoot 'readelf.txt'), ($header + "`n`n" + $segments + "`n`n" + $sections), [System.Text.UTF8Encoding]::new($false))
[System.IO.File]::WriteAllText((Join-Path $OutputRoot 'disassembly.txt'), $disassembly, [System.Text.UTF8Encoding]::new($false))
$nmOutput = (& $nm -n $elf) -join "`n"
[System.IO.File]::WriteAllText((Join-Path $OutputRoot 'symbols.txt'), $nmOutput, [System.Text.UTF8Encoding]::new($false))

$entryMatch = [regex]::Match($header, 'Entry point address:\s+0x([0-9a-fA-F]+)')
if (-not $entryMatch.Success) { throw 'Could not parse SPU ELF entry point' }
$entry = [Convert]::ToUInt32($entryMatch.Groups[1].Value, 16)
$entrySymbol = 'spu_func_{0:X8}' -f $entry

$discover = & $PythonExe (Join-Path $toolsRoot 'find_spu_functions.py') $elf --out (Join-Path $OutputRoot 'functions.json') 2>&1
$discover | Set-Content -LiteralPath (Join-Path $OutputRoot 'function_discovery.log') -Encoding utf8
$discover | ForEach-Object { Write-Host $_ }
if ($LASTEXITCODE -ne 0) { throw 'SPU function discovery failed' }

$report = Join-Path $OutputRoot 'lift_report.json'
$lift = & $PythonExe (Join-Path $toolsRoot 'spu_lifter.py') --auto-functions $elf --output $OutputRoot --report $report 2>&1
$lift | Set-Content -LiteralPath (Join-Path $OutputRoot 'lifter.log') -Encoding utf8
$lift | ForEach-Object { Write-Host $_ }
if ($LASTEXITCODE -ne 0) { throw 'SPU lifter failed' }

$functions = @(Get-Content -LiteralPath (Join-Path $OutputRoot 'functions.json') -Raw | ConvertFrom-Json)
$diagnostics = Get-Content -LiteralPath $report -Raw | ConvertFrom-Json
if ($functions.Count -ne 4) { throw "Expected four compiler function symbols, got $($functions.Count)" }
if (@($diagnostics.unsupported.PSObject.Properties).Count -ne 0) {
    throw 'The lifted image has unsupported SPU instructions; see lift_report.json'
}
if (-not (Test-Path -LiteralPath (Join-Path $OutputRoot 'spu_recomp.c'))) { throw 'Lifter source output is missing' }

$guestImage = Join-Path $OutputRoot 'guest_ls.bin'
& $PythonExe (Join-Path $fixtureRoot 'pack_local_store.py') $elf $guestImage
if ($LASTEXITCODE -ne 0) { throw 'SPU ELF local-store packing failed' }

$hostExe = Join-Path $OutputRoot 'spu_compiler_corpus.exe'
$runtimeHeader = Join-Path $upstreamRoot 'runtime\spu'
$entryDefine = "-DSPU_ENTRY_PC=0x$($entry.ToString('X'))u"
$hostArgs = @(
    '-std=c++20', '-O0', '-Wno-return-type-c-linkage', '-x', 'c++',
    "-DSPU_ENTRY_SYMBOL=$entrySymbol", $entryDefine,
    '-I', $OutputRoot, '-I', (Join-Path $toolsRoot 'harness'), '-I', $runtimeHeader,
    (Join-Path $OutputRoot 'spu_recomp.c'),
    (Join-Path $fixtureRoot 'runtime_harness.cpp'), '-o', $hostExe
)
Write-Host "+ $HostCxx $($hostArgs -join ' ')"
& $HostCxx @hostArgs
if ($LASTEXITCODE -ne 0) { throw "Host compilation failed with exit code $LASTEXITCODE" }
& $hostExe $guestImage
if ($LASTEXITCODE -ne 0) { throw "Lifted SPU execution failed with exit code $LASTEXITCODE" }

$lock = Get-Content -LiteralPath (Join-Path $repoRoot 'deps.lock.json') -Raw | ConvertFrom-Json
$manifest = [pscustomobject]@{
    generated_utc = [DateTime]::UtcNow.ToString('o')
    workspace = $workspaceRoot
    output_root = $OutputRoot
    ps3recomp_pin = $lock.ps3recomp.commit
    target = 'ELF32 big-endian EM_SPU'
    entry_point = ('0x{0:X}' -f $entry)
    toolchain = [pscustomobject]@{
        package = 'PS3DK v0.30.0 Windows x86_64'
        gcc = ((& $gcc --version | Select-Object -First 1) -join '').Trim()
        target_triple = ((& $gcc -dumpmachine | Select-Object -First 1) -join '').Trim()
        gcc_sha256 = (Get-FileHash -LiteralPath $gcc -Algorithm SHA256).Hash.ToLowerInvariant()
    }
    host_tools = [pscustomobject]@{
        python = ((& $PythonExe --version 2>&1 | Select-Object -First 1) -join '').Trim()
        cxx = ((& $HostCxx --version | Select-Object -First 1) -join '').Trim()
    }
    elf = [pscustomobject]@{
        file = [System.IO.Path]::GetFileName($elf)
        bytes = (Get-Item -LiteralPath $elf).Length
        sha256 = (Get-FileHash -LiteralPath $elf -Algorithm SHA256).Hash.ToLowerInvariant()
        discovered_functions = $functions.Count
        lifted_functions = @($diagnostics.functions).Count
        unsupported_instructions = $diagnostics.unsupported
        host_exit_code = 0
    }
    harness = 'Loads PT_LOAD segments into a zeroed 256 KiB local store; test stubs provide no channel, scheduler, or DMA services.'
    source_files = @('kernel.c', 'pack_local_store.py', 'runtime_harness.cpp', 'build_and_validate.ps1') | ForEach-Object {
        [pscustomobject]@{ path = $_; sha256 = (Get-FileHash -LiteralPath (Join-Path $fixtureRoot $_) -Algorithm SHA256).Hash.ToLowerInvariant() }
    }
}
$manifestPath = Join-Path $OutputRoot 'manifest.json'
[System.IO.File]::WriteAllText($manifestPath, ($manifest | ConvertTo-Json -Depth 8), [System.Text.UTF8Encoding]::new($false))
Write-Host "PASS: SPU compiler -> ELF -> function discovery -> lift -> host compile -> lifted execution"
Write-Host "Manifest: $manifestPath"
