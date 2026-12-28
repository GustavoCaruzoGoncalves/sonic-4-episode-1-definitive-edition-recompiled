#!/usr/bin/env python3
"""Write copies of the lifted PPU files whose functions take a restrict ctx.

`void func_X(ppu_context* ctx) {` becomes `(ppu_context* __restrict ctx)`: the
guest context is host memory that no guest address maps to, but every guest
store goes through a byte pointer, so without this the compiler reloads the
guest registers from memory after each one. The AOT directory is only read, so
its recorded hashes stay valid. Prints the files to compile, one per line.

The switch that resumes a function after a nonlocal return is also guarded, as
a normal entry (resume 0) went through its whole comparison tree.

android_aot_cr.py then moves the condition register into locals, and each call
gets the shared sequence of android_aot_fast.h. android_aot_mem.py lets runs of
guest accesses share one address check.
"""
import argparse
import re
import sys
from pathlib import Path

import android_aot_cr
import android_aot_mem

DEFINITION = re.compile(r"^((?:static )?void func_[0-9A-F]{8}(?:_original)?\(ppu_context\* )(ctx\) \{)", re.M)

RESUME = "try { switch (_aot_resume) { case 0: break;"
RESUME_GUARDED = "try { if (__builtin_expect(_aot_resume != 0, 0)) switch (ppu_fx_resume(_aot_resume)) { case 0: break;"
PCS = re.compile(r"^    const uint32_t _aot_pcs\[\] = \{(.*)\};$")
STACKS = re.compile(r"^    uint64_t _aot_stacks\[(\d+)\] = \{\};$")
FRAME = re.compile(r"^    ppu_aot_frame _aot\(ctx, _aot_pcs, _aot_stacks, (\d+)\);$")
CALL = re.compile(r"PPU_AOT_NOTE\(_aot, (\d+)\); ctx->lr = (0x[0-9A-F]+); (\w+\(ctx\)); "
                  r"DRAIN_TRAMPOLINE\(ctx\); PPU_AOT_AFTER\(_aot, (\d+)\);")
TAIL = re.compile(r"g_trampoline_fn = (\(void\(\*\)\(void\*\)\)func_[0-9A-F]{8}); return;")


def calls(text: str) -> str:
    """Use the shared call sequence, and frames that cost little to set up."""
    pcs: list[int] = []
    out = []

    def call(m):
        if m[1] != m[4] or pcs[int(m[1])] != int(m[2], 16):
            raise ValueError(f"call site does not match its resume point: {m[0]}")
        return f"PPU_FX_CALL({m[1]}, {m[3]});"

    for line in text.split("\n"):
        if m := PCS.match(line):
            pcs = [int(x.rstrip("u"), 16) for x in m[1].split(",") if x]
            line = line.replace("const uint32_t", "static const uint32_t", 1)
        elif m := STACKS.match(line):
            if int(m[1]) <= 64:
                line = f"    uint64_t _aot_stacks[{m[1]}];"
        elif m := FRAME.match(line):
            if int(m[1]) != len(pcs):
                raise ValueError(f"unexpected frame: {line}")
            if len(pcs) <= 64:
                line = line.replace(f"{m[1]});", f"{m[1]} | PPU_FX_STACKS_LAZY);")
        elif "PPU_AOT_NOTE" in line:
            line = CALL.sub(call, line)
        elif "g_trampoline_fn" in line:
            line = TAIL.sub(r"ppu_fx_tail(\1); return;", line)
        if line.startswith("    ") and ("PPU_AOT_" in line or re.search(r"g_trampoline_fn = \(|ctx.*DRAIN_TRAMP", line)):
            raise ValueError(f"unknown call sequence: {line}")
        out.append(line)
    return "\n".join(out)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("sources", type=Path, nargs="+")
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    total = 0
    texts = []
    for path in args.sources:
        text, count = DEFINITION.subn(r"\1__restrict \2", path.read_text(encoding="utf-8"))
        total += count
        texts.append(text.replace(RESUME, RESUME_GUARDED))
    texts, note = android_aot_cr.transform(texts)
    print(f"android_aot_fast: {note}", file=sys.stderr)
    count = {"seen": 0, "grouped": 0, "runs": 0}
    texts = [android_aot_mem.transform(calls(text), count) for text in texts]
    print(f"android_aot_mem: {count['grouped']} of {count['seen']} accesses in {count['runs']} runs", file=sys.stderr)
    for path, text in zip(args.sources, texts):
        target = args.out / path.name
        if not target.exists() or target.read_text(encoding="utf-8") != text:
            target.write_text(text, encoding="utf-8", newline="\n")
        print(target.as_posix())
    if not total:
        print("android_aot_fast: no lifted function was found", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
