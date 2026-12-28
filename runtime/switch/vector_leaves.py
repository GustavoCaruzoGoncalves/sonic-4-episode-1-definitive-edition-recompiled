"""Vector functions of the game that call nothing, such as the mixer's filter and the matrix
products. The lifter keeps the vector registers in the context, in memory; here they become
locals for the length of the function. Where a function is mostly multiply-adds and has no
scalar arithmetic, it also runs with the processor's own default-NaN and flush-to-zero modes
instead of six tests around each of them (nx_vmx.h, nx_vmaddfp)."""
import re
from pathlib import Path
HEAD = re.compile(r"^(?:static )?(?:[\w:<>]+) ((?:func|fn)_[0-9A-F]{8})\((?:ppu_context\*[^)]*)\)\s*\{\s*$")
CALLS = re.compile(r"\b(?:(?:func|fn)_[0-9A-F]{8}\w*|nx_icall|nx_compat|nx_outermost|nx_drain|\w*hle\w*|ps3_indirect_\w+|lv2_\w+|\w*DRAIN\w*|NX_OUTERMOST|ppu_aot_\w+)\s*\(")
VR = re.compile(r"\bctx->vr\[([^\]]+)\]")
MODE_FROM = 12

def body(lines, mode):
    text = "".join(lines[1:-1])
    regs = sorted({int(n) for n in VR.findall(text)})
    text = VR.sub(lambda m: f"_v{int(m[1])}", text).replace("ctx->vscr", "_vscr")
    if mode: text = text.replace("vmx_vmaddfp(", "nx_vmaddfp(")
    save = " ".join(f"ctx->vr[{n}] = _v{n};" for n in regs)
    text = re.sub(r"\breturn\b([^;]*);", lambda m: "{ " + save + f" return{m[1]}; }}", text)
    load = "    const uint32_t _vscr = ctx->vscr;\n    auto " + ", ".join(f"_v{n} = ctx->vr[{n}]" for n in regs) + ";\n"
    # a function that ends without a return statement
    last = "" if re.search(r"return[^;]*; \}\s*$", text.rstrip()) else "    " + save + "\n"
    return load + text + last

def convert(lines, name):
    text = "".join(lines[1:])
    refs = VR.findall(text)
    if len(refs) < 24 or CALLS.search(text) or not all(r.isdigit() for r in refs): return None
    if re.search(r"ctx->vscr\s*=[^=]|&ctx->vscr|\(ctx\b(?!\))|,\s*ctx\s*[,)]", text): return None
    plain = lines[0] + body(lines, False) + "}\n"
    scalar = re.search(r"ctx->fpr|\b_f\d+\b|\bdouble\b|\bfloat\b", text)
    if scalar or len(re.findall(r"\bvmx_vmaddfp\(", text)) < MODE_FROM: return plain, False
    return lines[0] + "    const nx_vector_mode _mode(ctx->vscr);\n" + body(lines, True) + "}\n", True

def convert_all(files):
    done, moded = [], []
    for f in files:
        out, cur, name, changed = [], None, None, False
        for l in Path(f).read_text().splitlines(keepends=True):
            if cur is None:
                m = HEAD.match(l)
                if not m: out.append(l); continue
                cur, name = [l], m[1]
                continue
            cur.append(l)
            if l.startswith("}"):
                new = convert(cur, name)
                if new:
                    changed = True; done.append(name); out.append(new[0])
                    if new[1]: moded.append(name)
                else: out += cur
                cur = None
        if changed: Path(f).write_text("".join(out + (cur or [])))
    return done, moded

def whole(files):
    """Guest quadwords in one piece: nx_ld16 and nx_st16 in nx_vmx.h."""
    n = 0
    for f in files:
        s = Path(f).read_text()
        new = re.sub(r"\bvm_raw_(ld|st)16\(", r"nx_\g<1>16(", s)
        n += s.count("vm_raw_ld16(") + s.count("vm_raw_st16(")
        if new != s: Path(f).write_text(new)
    return n

BENCH = """
#include <stdio.h>
extern "C" uint64_t nx_ticks_now(void);
/* The four forms on the mixer's real state: same input, output compared, time for each. */
static __attribute__((noinline, cold)) void nx_mixer_bench(ppu_context* ctx)
{
    void (*const form[4])(ppu_context*) = { func_001CCAE4_v0, func_001CCAE4_v1, func_001CCAE4_v2, func_001CCAE4_v3 };
    static ppu_context c, first; static uint8_t before[10][16384], after[10][16384], state[0x1400], state0[0x1400], out0[4][16];
    const uint32_t base = (uint32_t)ctx->gpr[4]; uint32_t at[10], size[10]; unsigned rings = 0;
    const auto w = [](uint32_t a) { uint32_t v; memcpy(&v, vm_base + a, 4); return __builtin_bswap32(v); };
    for (uint32_t o = 0xED0; o <= 0x10B0; o += 0x60) { const uint32_t b = w(base + o + 4), m = w(base + o + 0x14); const uint32_t bytes = (m + 1) * 4;
        fprintf(stderr, "[mixer] ring +%X at %X mask %X\\n", o, b, m); if (b && bytes && bytes <= 16384 && rings < 10) { at[rings] = b; size[rings++] = bytes; } }
    memcpy(state, vm_base + base, sizeof state); for (unsigned r = 0; r < rings; ++r) memcpy(before[r], vm_base + at[r], size[r]);
    const auto reset = [&] { memcpy(vm_base + base, state, sizeof state); for (unsigned r = 0; r < rings; ++r) memcpy(vm_base + at[r], before[r], size[r]); c = *ctx; };
    for (int g = 0; g < 8; ++g) {
        static const int order[8] = { 0, 0, 0, 2, 2, 1, 3, 0 }; const int f = order[g]; reset(); unsigned bad = 0;
        for (int i = 0; i < 64; ++i) { for (int k = 1; k <= 10; ++k) c.gpr[k] = ctx->gpr[k]; c.vr[2] = ctx->vr[2]; form[f](&c); }
        if (g < 2 && !f) fprintf(stderr, "[mixer] vscr %08X\\\\n", ctx->vscr);
        if (!g) { first = c; memcpy(state0, vm_base + base, sizeof state); for (unsigned r = 0; r < rings; ++r) memcpy(after[r], vm_base + at[r], size[r]); for (int k = 0; k < 4; ++k) memcpy(out0[k], vm_base + (uint32_t)ctx->gpr[7 + k], 16); }
        else { for (unsigned k = 0; k < sizeof state; k += 4) if (memcmp(state0 + k, vm_base + base + k, 4)) { ++bad; if (bad < 6) fprintf(stderr, "[mixer] v%d: state +%X %08X, was %08X\\\\n", f, k, w(base + k), __builtin_bswap32(*(uint32_t*)(state0 + k))); } for (unsigned r = 0; r < rings; ++r) bad += 2 * (memcmp(after[r], vm_base + at[r], size[r]) != 0); for (int k = 0; k < 4; ++k) bad += 100 * (memcmp(out0[k], vm_base + (uint32_t)ctx->gpr[7 + k], 16) != 0);
               for (int k = 0; k < 32; ++k) bad += 10000 * (first.gpr[k] != c.gpr[k]) + 1000000 * (memcmp(&first.vr[k], &c.vr[k], 16) != 0); }
        uint64_t best = ~0ull, all = 0;
        for (int round = 0; round < 40; ++round) { reset(); const uint64_t t = nx_ticks_now();
            for (int i = 0; i < 32; ++i) { for (int k = 1; k <= 10; ++k) c.gpr[k] = ctx->gpr[k]; form[f](&c); }
            const uint64_t d = nx_ticks_now() - t; all += d; if (d < best) best = d; }
        fprintf(stderr, "[mixer] v%d: best %.2f us, mean %.2f us, differences %u\\n", f, best / 32.0 / 19.2, all / 40.0 / 32.0 / 19.2, bad);
    }
    reset();
}
void func_001CCAE4(ppu_context* ctx)
{
    static uint64_t calls, ticks, said; const uint64_t t = nx_ticks_now();
    if (++calls == 60000) nx_mixer_bench(ctx);
    func_001CCAE4_v2(ctx);
    ticks += nx_ticks_now() - t;
    if (calls - said >= 100000) { fprintf(stderr, "[mixer] %llu calls, %.2f us each in the game\\n", (unsigned long long)calls, ticks / 19.2 / (calls - said)); said = calls; ticks = 0; }
}
"""
def bench(files):
    """Experiment (--mixer-bench): the forms of func_001CCAE4 side by side. Run on files whole() has not seen."""
    name = "func_001CCAE4"
    for f in files:
        s = Path(f).read_text()
        m = re.search(r"^void func_001CCAE4\(ppu_context\* __restrict ctx\) \{\n.*?^\}\n", s, re.M | re.S)
        if not m: continue
        old = m[0]; one = re.sub(r"\bvm_raw_(ld|st)16\(", r"nx_\g<1>16(", old)
        mode = lambda t: t.split("{", 1)[0] + "{ const nx_vector_mode _mode(ctx->vscr);\n" + body(t.splitlines(keepends=True), True) + "}\n"
        two = mode(one); three = mode(old)        # the last: registers and mode, but halves
        forms = [re.sub(name + r"\(", f"{name}_v{i}(", t, count=1).replace("void ", "static __attribute__((noinline)) void ", 1) for i, t in enumerate((old, one, two, three))]
        Path(f).write_text(s.replace(old, "".join(forms) + BENCH.replace("\\\\n", "\\n")))
        return True
    return False
