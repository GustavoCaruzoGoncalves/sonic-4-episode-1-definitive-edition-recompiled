# Compiler generated PPU corpus

This fixture suite is authored C, compiled by the PS3DK PPU compiler, then run
through the exact-hash-pinned `ps3recomp` loader and lifter. It builds four
ELF64 big-endian `ET_EXEC` images for `EM_PPC64`, with DWARF, OPD and TOC data.
The programs link without a CRT or firmware imports so the test isolates code
generation and analysis.

## Coverage

- `control.c`: signed/unsigned arithmetic, conditional branches, switch,
  nested loops, recursion, direct and indirect calls, stack frames, arguments,
  struct-by-value, arrays, global data, BSS, pointers and big-endian byte order.
- `floating.c`: single/double arithmetic, comparisons and global/BSS access.
- `vmx.c`: compiler-generated AltiVec/VMX add, xor and select operations, vector
  arguments/returns, and vector stack loads/stores.
- `jump_table.c`: an optimized dense switch whose dispatch is checked for a
  compiler-emitted CTR branch table and then exercised through lifted code.

The PPU source `main` functions contain expected-result assertions. The host
execution adapter maps the ELF's `PT_LOAD` image into a reserved 32-bit guest
address range, provides big-endian memory access, and dispatches lifted
indirect calls through the generated function table. It is a deliberately
small test adapter, not a second PS3 runtime. It does not execute the PPU ELF
on a Cell processor or in RPCS3; it executes the lifter's native output and
reports the PPU `main` return value.

## Reproduce

From Windows PowerShell in this repository, run:

```powershell
& .\tests\fixtures\ppu_compiler_corpus\build_and_validate.ps1
```

By default, the script uses the PS3DK v0.30.0 Windows package under
`G:\PS3RecompCodex\tools\ps3dk-v0.30.0`, CMake at
`C:\Program Files\CMake\bin\cmake.exe`, and the workspace's llvm-mingw Python
and Clang. It clears inherited `PATH` for tool discovery and refuses to write
outside `G:\PS3RecompCodex`. Each run gets a new timestamped directory under
`build_codex\ppu-compiler-corpus_runs`; no prior run is overwritten.

The generated `manifest.json` records tool versions, the pinned recompiler
revision, image hashes and sizes, OPD/DWARF discovery counts, lifter-reported
function totals, boundary-recovery and jump-table diagnostics, import counts,
debug section presence, source hashes, checked instruction families, DWARF ABI
reports, and the lifted program exit status. The PPU compiler images
and host executables are retained alongside loader/lifter output in that run.

## Limits

This validates only the listed compiler-generated patterns and the pinned
loader/lifter against self-authored programs. It is not a differential test
against retail Sonic 4, does not establish broad PPU ABI/ISA coverage, does
not validate HLE/firmware integration, and is not a PS3 hardware or RPCS3 run.
