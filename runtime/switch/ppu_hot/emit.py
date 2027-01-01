"""Write the PPU sources again as native functions: emit.py --elf ELF --out DIR SOURCE...

Every function that analysis.py shows to be balanced becomes fn_X(ctx, r1, r3, ...): what it
reads arrives as arguments, what callers read leaves as the result, r14-r31 are plain locals
(so the host's own calling convention keeps them), and nothing is checked after a call because
the check cannot fail. func_X(ctx) stays as an adapter for everyone who only has a context:
the function table, the runtime, hooks and the few functions that keep the old contract.
"""
import argparse, os, re, sys
from pathlib import Path
import analysis as A
from analysis import bits, mask, TOKEN, reg, SP, TOC, TLS, LR, CTR, XER, NONVOL, VOLATILE

TOC_VALUE = 0x0032D5B0
TOC_SECTION = TOC_VALUE - 0x8000
def name(r): return f"_r{r}" if r < 32 else f"_f{r - 32}" if r < 64 else {LR: "_lr", CTR: "_ctr", XER: "_xer"}[r]
def field(r): return f"ctx->gpr[{r}]" if r < 32 else f"ctx->fpr[{r - 32}]" if r < 64 else {LR: "ctx->lr", CTR: "ctx->ctr", XER: "ctx->xer"}[r]
def ctype(r): return "double" if 32 <= r < 64 else "uint32_t" if r == XER else "uint64_t"
def params(f): return list(bits(f.live_in))
def primary(f):
    d = f.demand & f.mod
    return 3 if d >> 3 & 1 else 33 if d >> 33 & 1 else None
def extras(f):
    p = primary(f); d = f.demand & f.mod
    return list(bits(d & ~(1 << p) if p is not None else d))
def signature(f):
    p = primary(f)
    return f"{'void' if p is None else ctype(p)} fn_{f.address:08X}(ppu_context* __restrict ctx{''.join(f', {ctype(r)} {name(r)}' for r in params(f))})"

GROUP = re.compile(r"^(_g\d+) = ppu_fx_(?:rd|wr)\(")
STACK_LD = re.compile(r"(?:vm_read(\d+)\(|ppu_fx_gld(\d+)\((_g\d+), \d+u, )(ctx->gpr\[1\] \+ (?:\(int64_t\)\()?-?(?:0x)?[0-9A-Fa-f]+\)?)\)")
STACK_ST = re.compile(r"(?:vm_write(\d+)\(|ppu_fx_gst(\d+)\((_g\d+), \d+u, )(ctx->gpr\[1\] \+ (?:\(int64_t\)\()?-?(?:0x)?[0-9A-Fa-f]+\)?), ")
TOC_LD = re.compile(r"(?:vm_read(32|64)\(|ppu_fx_gld(32|64)\(_g\d+, \d+u, )ctx->gpr\[2\] \+ (?:\(int64_t\)\()?(-?(?:0x)?[0-9A-Fa-f]+)\)?\)")
TOC_GROUP = re.compile(r"^_g\d+ = ppu_fx_rd\(ctx->gpr\[2\] \+")
TOC_ST = re.compile(r"(?:vm_write\d+\(|ppu_fx_gst\d+\(_g\d+, \d+u, |ppu_fx_wr\()ctx->gpr\[2\]")
SET_TOC = re.compile(r"^ctx->gpr\[2\] = [^;]*;(?: */\*.*\*/)?$")

def valid_sets(p, f):
    """Registers that may hold a value the function was given or made, before each line."""
    v = [None] * (f.n + 1)
    v[1] = f.live_in
    work = [1]
    while work:
        i = work.pop()
        if i >= f.n - 1: continue
        o = v[i]
        k = f.kind[i]
        if k == "call":
            g = p.at[f.target[i]]
            o = o & ~VOLATILE | reload(p, f, i) if g.compat else o & ~g.mod | g.demand & g.mod
        elif k in ("icall", "syscall"): o = o & ~VOLATILE | reload(p, f, i)
        elif k not in ("skip", "label") and i not in f.gone: o |= f.define[i]
        for j in f.succ[i]:
            if v[j] is None or v[j] | o != v[j]: v[j] = (v[j] or 0) | o; work.append(j)
    return v

def after(f, i):
    live = 0
    for j in f.succ[i]: live |= f.live[j] if j < f.n - 1 else f.demand
    return live

def reload(p, f, i):
    want = after(f, i) & VOLATILE
    return want & A.RESULTS | (p.hard(f, i, want & ~A.RESULTS) if want & ~A.RESULTS else 0)

def native(p, f, options):
    valid = valid_sets(p, f)
    used = f.live_in
    prim, extra = primary(f), extras(f)
    out = []
    w = out.append
    text = f.text
    frame_read = any(re.search(r"\(ctx->gpr\[1\] \+ 0x0\)", t) for t in text)

    def local(t):
        nonlocal used
        t = t.replace(A.SO, "0u").replace("ctx->xer >> 31", "0u >> 31")
        t = TOC_LD.sub(lambda m: options.constant(TOC_VALUE + int(m[3], 0), int(m[1] or m[2])), t)
        t = STACK_LD.sub(lambda m: f"nx_sld{m[1] or m[2]}(_vb, {m[4]})", t)
        t = STACK_ST.sub(lambda m: f"nx_sst{m[1] or m[2]}(_vb, {m[4]}, ", t)
        def one(m):
            nonlocal used
            r = reg(m)
            if r == TOC: return f"0x{TOC_VALUE:X}ull"
            if r == TLS: return m[0]
            used |= 1 << r
            return name(r)
        return TOKEN.sub(one, t)
    def value(r, i):
        nonlocal used
        used |= 1 << r
        return name(r) if (valid[i] or 0) >> r & 1 else "0"
    def leave():
        nonlocal used
        for r in extra: used |= 1 << r
        if prim is not None: used |= 1 << prim
        return "".join(f"{field(r)} = {name(r)}; " for r in extra) + ("return;" if prim is None else f"return {name(prim)};")
    def call(i, tail=False):
        nonlocal used
        g = p.at[f.target[i]]
        if g.compat: return through(i, f"nx_compat(ctx, func_{g.address:08X})", True)
        c = f"fn_{g.address:08X}(ctx{''.join(', ' + value(r, i) for r in params(g))})"
        gp, ge = primary(g), extras(g)
        if tail and gp == prim and ge == extra: return f"return {c};" if prim is not None else f"{c}; return;"
        if gp is not None: used |= 1 << gp; c = f"{name(gp)} = {c}"
        for r in ge: used |= 1 << r
        return c + ";" + "".join(f" {name(r)} = {field(r)};" for r in ge) + (" " + leave() if tail else "")
    def through(i, c, whole=False, args=None):
        """A call by the old contract: arguments and results in the context."""
        nonlocal used
        v = valid[i] or 0
        give = (args if args is not None else p.soft | (p.at[f.target[i]].reads if f.kind[i] in ("call", "tail") else 0) | (mask(CTR) if f.kind[i] in ("icall", "computed") else 0)) & v & ~mask(SP)
        s = f"ctx->gpr[1] = {value(SP, i)}; " + "".join(f"{field(r)} = {value(r, i)}; " for r in bits(give))
        keep = list(bits(v & NONVOL)) if whole else []
        back = reload(p, f, i) if f.kind[i] not in ("tail", "computed") else f.demand & f.mod
        for r in keep: used |= 1 << r
        used |= back
        s = "".join(f"const {ctype(r)} _k{r} = {field(r)}; {field(r)} = {name(r)}; " for r in keep) + s
        s += c + "; " + "".join(f"{field(r)} = _k{r}; " for r in keep) + "".join(f"{name(r)} = {field(r)}; " for r in bits(back))
        return "{ " + s + "}"
    for i in range(1, f.n - 1):
        k, t = f.kind[i], text[i]
        if i in f.gone or k == "skip" or not t or not f.reached[i]:
            continue
        if k == "label":
            if t.startswith("aot_resume_"): continue
            w(f"{t.split(':')[0]}: ;")
            if i in f.loops: w("    PPU_SCHEDULE(ctx);")
            continue
        if k in ("call", "icall"):
            site = int(A.CALL.match(t)[1])
            if k == "call": 
                c = call(i)
                w("        " + (c.replace("nx_compat(ctx, ", f"nx_compat(ctx, 0x{f.pcs[site]:X}u, ") if p.at[f.target[i]].compat else c))
            else: w("        " + through(i, f"nx_icall(ctx, 0x{f.pcs[site]:X}u)"))
            continue
        if k == "syscall": w("        " + through(i, "lv2_syscall(ctx)", args=mask(*range(3, 12)))); continue
        if k == "stub":
            w("        " + "".join(f"{field(r)} = {value(r, i)}; " for r in bits(A.STUB_ARGS | mask(SP))) + t.split(";")[0] + "; nx_drain(ctx); " + "".join(f"{name(r)} = {field(r)}; " for r in bits(f.demand & f.mod)) + leave())
            used |= f.demand & f.mod
            continue
        if k == "tail":
            c = call(i, True)
            if p.at[f.target[i]].compat: c = c.replace("nx_compat(ctx, ", "nx_compat(ctx, 0u, ") + " " + leave()
            w("        " + local(A.TAIL.sub("@", t)).replace("@", "{ " + c + " }")); continue
        if k == "computed":
            t = local(t).replace("ps3_indirect_call(ctx); return;", through(i, "nx_icall(ctx, 0u)") + " " + leave())
            w("        " + re.sub(r"\} return;$", "}", t)); continue
        if SET_TOC.match(t): continue
        m = GROUP.match(t)
        if m and m[1] in f.stacks or TOC_GROUP.match(t): continue
        if (m := A.PUSH.match(t)) and not frame_read: t = f"ctx->gpr[1] += {m[4]};"
        t = local(t)
        if k == "exit": t = re.sub(r"\breturn;", lambda m: "{ " + leave() + " }", t)
        w("        " + t)
    body = "\n".join(out)
    if prim is not None: used |= 1 << prim
    decl = [r for r in bits(used & ~f.live_in & ~mask(TOC, TLS))]
    head = [signature(f) + " {"]
    if "_vb" in body: head.append("    uint8_t* const _vb = nx_vb;")
    for ty in ("uint64_t", "double", "uint32_t"):
        rs = [r for r in decl if ctype(r) == ty]
        if rs: head.append(f"    {ty} " + ", ".join(f"{name(r)} = 0" for r in rs) + ";")
    end = "" if re.search(r"return[^;]*; ?\}?$", out[-1] if out else "") else ("    " + leave() + "\n" if prim is None else "    __builtin_unreachable();\n")
    head.append("    PPU_MM_SNAP")
    return "\n".join(head) + "\n" + body + "\n" + end + "}\n" + adapter(f)

def adapter(f):
    p = primary(f)
    c = f"fn_{f.address:08X}(ctx{''.join(', ' + field(r) for r in params(f))})"
    if p is not None: c = f"const {ctype(p)} _v = {c}"
    return (f"NX_ADAPTER void func_{f.address:08X}(ppu_context* __restrict ctx) {{ NX_OUTERMOST(ctx, func_{f.address:08X}); const uint64_t _l = ctx->lr, _s = ctx->gpr[1]; "
            f"{c}; ctx->lr = _l; ctx->gpr[1] = _s;" + (f" {field(p)} = _v;" if p is not None else "") + " }")

def main():
    a = argparse.ArgumentParser(); a.add_argument("--elf", required=True); a.add_argument("--out", type=Path, required=True)
    a.add_argument("--registers", type=Path, required=True, help="folder of ppu_registers.py, for the functions that keep the old contract")
    a.add_argument("sources", nargs="+"); o = a.parse_args()
    sys.path.insert(0, str(o.registers)); import ppu_registers
    p = A.Program(o.sources, o.elf); p.solve()
    # The table of contents: nothing in the program writes to it by r2, so its words are constants.
    # (NX_TOC_CHECK in host_shim.cpp compares it with the file while the game runs.)
    writes = sum(1 for f in p.functions for t in f.text if TOC_ST.search(t))
    if writes: raise SystemExit(f"{writes} stores to the table of contents")
    folded = [0]
    def constant(a, bits_):
        for va, d in p.data:
            if va == TOC_SECTION and va <= a and a + bits_ // 8 <= va + len(d):
                folded[0] += 1
                return f"0x{int.from_bytes(d[a - va:a - va + bits_ // 8], 'big'):X}{'u' if bits_ == 32 else 'ull'}"
        return f"vm_read{bits_}(0x{a:X}ull)"
    o.constant = constant
    o.out.mkdir(parents=True, exist_ok=True)
    (o.out / "nx_native_functions.h").write_text("#pragma once\n" + "\n".join(signature(f) + ";" for f in p.native) + "\n")
    by = {}
    for f in p.functions: by.setdefault(f.file, []).append(f)
    left = 0
    for path in o.sources:
        lines = Path(path).read_text().split("\n")
        new, at = [], 0
        for f in by.get(str(path), []):
            new += lines[at:f.first]
            if not f.compat: new.append(native(p, f, o))
            else:
                part = lines[f.first:f.last + 1]
                if len(part) > 1:
                    try: part = ppu_registers.function(part)
                    except ppu_registers.Unknown: left += 1
                new += part
            at = f.last + 1
        new += lines[at:]
        text = "\n".join(new)
        target = o.out / Path(path).name
        if not target.exists() or target.read_text() != text: target.write_text(text)
    print(f"{len(p.native)} native functions, {len(p.functions) - len(p.native)} with the old contract, {folded[0]} constants from the table of contents")

if __name__ == "__main__": main()
