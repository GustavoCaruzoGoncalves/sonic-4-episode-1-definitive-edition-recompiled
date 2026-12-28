"""direct.py FROM [TO]: the output of emit.py with guest loads and stores written for NX_DIRECT."""
import re, shutil, sys
from pathlib import Path
src = Path(sys.argv[1]); dst = Path(sys.argv[-1]); dst.mkdir(exist_ok=True); n = [0, 0, 0, 0, 0]
REF = re.compile(r"(?<![\w])(?:vm_read32\(|ppu_fx_gld32\(_g\d+, \d+u, )([^();]* \+ (?:0x8|\(int64_t\)\(8\)))\)")
HOT = set((Path(__file__).resolve().parent / "hot_functions.txt").read_text().split())
GROUP = re.compile(r"^ *(_g\d+) = nx_wr\((.*), (\d+)u\);$")
def unused(t):
    """Groups whose accesses all became direct ones: the test is made and nobody looks at it."""
    L = t.split("\n"); keep = []
    for i, l in enumerate(L):
        m = GROUP.match(l)
        if m:
            word, set_, used = re.compile(r"\b" + m[1] + r"\b"), re.compile(r"^ *" + m[1] + " = "), False
            for q in L[i + 1:]:
                if q.startswith("}") or set_.match(q): break
                if word.search(q): used = True; break
            if not used: n[2] += 1; continue
        keep.append(l)
    return "\n".join(keep)
# What has to be in the generated function for the host's version to stand in for it.
LEAVES = {
    "00216F74": ("uint64_t _r3, uint64_t _r4, uint64_t _r5)", ("loc_002170FC", "ppc_rldicl(_r4, 0, 52)"), "if (nx_copy(_r3, _r4, _r5)) return (uint32_t)_r3;"),
    "00169148": ("uint64_t _r3, uint64_t _r4)", ("0x258B30u", "(int64_t)(-12)"), "nx_material_key(ctx, _r3, _r4); return;"),
    "0016DFA0": ("uint64_t _r1, uint64_t _r3)", ("fn_0015E230(", "fn_0015E378(", "fn_0015E2C8(", "fn_0015BA30("), "return nx_matrix_scale(nx_vb_final + (uint32_t)_r3);"),
}
def leaves(t):
    for a, (args, has, call) in LEAVES.items():
        m = re.search(r"^\w+ fn_" + a + r"\(([^\n]*) \{\n(.*?)^\}$", t, re.M | re.S)
        if not m: continue
        if not m[1].endswith(args) or not all(h in m[2] for h in has): raise SystemExit(f"fn_{a} is not the function its host version was written for")
        t = t[:m.start(2)] + "    " + call + "\n" + t[m.start(2):]; n[4] += 1
    return t
def hot(t):
    """Stores and checkpoints without a call, in the functions that run often enough to pay for the code."""
    def one(m):
        if m[1] not in HOT: return m[0]
        n[3] += 1
        return re.sub(r"(?<!\w)vm_write(8|16|32|64)\(", r"nx_ost\1(", m[0]).replace("PPU_SCHEDULE(ctx);", "NX_SCHEDULE_HERE(ctx);").replace("nx_ref32(", "nx_ref32_here(")
    return re.sub(r"^(?:void|double|uint32_t|uint64_t) fn_([0-9A-F]{8})\([^\n]*\{\n.*?^\}$", one, t, flags=re.M | re.S)
for f in src.iterdir():
    if not f.name.startswith("ppu_recomp_boot_"): src == dst or shutil.copy2(f, dst / f.name); continue
    t, k = REF.subn(r"nx_ref32(\1)", f.read_text()); n[0] += k
    t = re.sub(r"(?<!\w)ppu_fx_gld(\d+)\(", r"nx_gld\1(", t); t, k = re.subn(r"(?<!\w)ppu_fx_rd\(", "nx_rd(", t); n[1] += k
    t = re.sub(r"(?<!\w)ppu_fx_wr\(", "nx_wr(", t)
    t = leaves(hot(unused(t)))
    (dst / f.name).write_text(t)
print(n[0], "loads that can be the ref word,", n[1], "groups dropped,", n[2], "unused store groups,", n[3], "hot functions,", n[4], "leaves for the host")
if n[4] != len(LEAVES): raise SystemExit("a leaf is missing")
