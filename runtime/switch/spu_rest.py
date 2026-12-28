"""Voices at rest are passed over: nx_spu_rest.h says what that is and why it is the same program.
usage: spu_rest.py SPU_RECOMP.C  (in place, after spu_lanes.py)"""
import re, sys
from pathlib import Path

def convert(path):
    s = Path(path).read_text()
    a = re.search(r"^void \w*spu_func_00000A08\(spu_context\* ctx\)\n\{", s, re.M)
    if not a: return 0
    b = s.index("\n}", a.end())
    body = s[a.end():b]
    head = "B_0000357C:;\n"
    # the loop as it was read: index in r83, byte offset in r84, array object in r81, both arguments of the fetch set before
    need = ("r84 = spu_ai(r84, 4);", "nx_region_word((r38._u32[0] + 0x10), r38._u32[0])", "spu_func_00002800);", "ctx->gpr[4] = r4;")
    if body.count(head) != 1 or not all(n in body for n in need): raise SystemExit("spu_rest: the voice loop is not the one this was written for")
    body = body.replace(head, head + "    { const uint32_t _n = nx_rest(_ls, r1._u32[0], r81._u32[0], r83._u32[0]);\n"
                                     "      if (_n) { r83 = spu_ai(r83, (int)_n); r84 = spu_ai(r84, (int)(4 * _n)); r4 = r83; } }\n")
    s = s[:a.end()] + body + s[b:]
    s = s.replace('#include "spu_region.h"\n', '#include "spu_region.h"\n#include "nx_spu_rest.h"\n', 1)
    Path(path).write_text(s)
    return 1

if __name__ == "__main__": print("voice loops:", sum(convert(f) for f in sys.argv[1:]))
