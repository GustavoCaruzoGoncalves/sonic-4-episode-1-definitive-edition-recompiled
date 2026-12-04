# Compiler-generated SPU corpus

`kernel.c` is authored for this repository and compiled to a big-endian SPU ELF
with PS3DK's SPU GCC. The reproducible driver also runs the hash-pinned
`find_spu_functions.py` and `spu_lifter.py`, preserves their outputs and writes
a machine-readable manifest. No PS3 game assets or protected payloads are used.

The sample covers scalar signed/unsigned branch conditions, loops, nested call
frames, recursion, local stack data, global and BSS accesses, and compiler
generated SPU vector arithmetic. Its `main` returns zero only if its internal
expected-result checks succeed.

This is a toolchain and lifter input test, not a console/SPURS scheduling test.
The validated path is ELF generation, function discovery, disassembly, lifting,
host compilation, and lifted execution. The host harness loads PT_LOAD segments
into a test local store and checks the program's return value. It is not the
production runtime and stubs channel, scheduler, and DMA services; this does
not establish real SPU hardware or RPCS3 execution, broad ISA coverage, or
game-specific compatibility.
