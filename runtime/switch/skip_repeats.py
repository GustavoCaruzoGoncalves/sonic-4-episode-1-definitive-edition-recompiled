"""The game's command writers call nx_skip.h: they return when what they would write is already in place.

convert(files) changes the generated sources in place. Every function named below must be found
exactly once, or nothing is changed. Only for functions with real arguments (--native-ppu)."""
import re
SWAP = "__builtin_bswap"
HOOKS = {
    "00186F0C": f"if (nx_skip_constants(0, (uint32_t)_r4, (uint32_t)_r5, 4)) NX_SKIP_RETURN({SWAP}64(*(uint64_t*)(vm_base + (uint32_t)_r5 + 8)))",
    "00185E94": "if ((uint32_t)_r6 && nx_skip_constants(1, (uint32_t)(_r4 + _r7), (uint32_t)_r5, (uint32_t)_r6)) NX_SKIP_RETURN(_f1)",
    "00185CA8": f"if (nx_skip_constants(2, (uint32_t)_r4, (uint32_t)_r5, 1)) NX_SKIP_RETURN((ctx->fpr[1] = _f1, (uint64_t){SWAP}32(*(uint32_t*)(vm_base + 0x460418u))))",
    "00186730": "if (nx_skip_program((uint32_t)_r3)) NX_SKIP_RETURN(_f1)",
    "0017A648": "if (nx_skip_pixel((uint32_t)_r3, (uint32_t)_r4, (uint32_t)_r5)) NX_SKIP_RETURN((ctx->fpr[1] = _f1, (uint64_t)0))",
    "00155F68": "if (nx_skip_render_state((uint32_t)_r3, (uint32_t)_r4)) NX_SKIP_RETURN(_f1)",
    # other ways to the same registers
    **{x: "nx_skip_forget();" for x in ("001861F4", "001FF35C")},
    **{x: "nx_skip_forget_state();" for x in ("00173F5C", "00177314", "00150D6C", "00151CA0", "00167FBC", "00187DFC", "00173990", "00176CF0", "001FCB04")},
}
def convert(files):
    text, count = {p: p.read_text() for p in files}, dict.fromkeys(HOOKS, 0)
    for p in files:
        for x, hook in HOOKS.items():
            text[p], n = re.subn(rf"(\n(?:void|double|uint64_t) fn_{x}\(ppu_context\* __restrict ctx[^;\n{{]*\{{)", lambda m: m[1] + " " + hook, text[p]); count[x] += n
    bad = {x: n for x, n in count.items() if n != 1}
    assert not bad, f"skip_repeats: found {bad}, each must be found once"
    changed = [p for p in files if "nx_skip_" in text[p]]
    for p in changed: p.write_text('#include "nx_skip.h"\n#define NX_SKIP_RETURN(x) return (x);\n' + text[p])
    return len(changed)
