"""The lifter writes vperm, lvlx, lvrx, lvsl and lvsr as loops over bytes. Each is one table
lookup or addition for NEON. The results are the same byte for byte: tests/test_vmx_neon.c."""
import re
from pathlib import Path

V = r"&ctx->vr\[(\d+)\]"
RULES = [
    (re.compile(r"\{ uint8_t\* a = \(uint8_t\*\)" + V + r"; uint8_t\* b = \(uint8_t\*\)" + V + r"; uint8_t\* c = \(uint8_t\*\)" + V + r"; uint8_t\* d = \(uint8_t\*\)" + V +
                r"; uint8_t tmp\[16\]; for \(int i = 0; i < 16; i\+\+\) \{ uint8_t sel = c\[i\] & 0x1F; tmp\[i\] = \(sel < 16\) \? a\[sel\] : b\[sel - 16\]; \} memcpy\(d, tmp, 16\); \}"),
     r"nx_vperm(&ctx->vr[\4], &ctx->vr[\1], &ctx->vr[\2], &ctx->vr[\3]);"),
    (re.compile(r"\{ uint64_t ea = (.+?); uint32_t sh = \(uint32_t\)\(ea & 0xF\); uint8_t\* m = vm_base \+ \(uint32_t\)\(ea & ~0xFULL\); uint8_t\* d = \(uint8_t\*\)" + V +
                r"; for \(int i = 0; i < 16; i\+\+\) d\[i\] = \(sh \+ \(uint32_t\)i < 16\) \? m\[sh \+ i\] : 0; \}"), r"nx_lvlx(&ctx->vr[\2], \1);"),
    (re.compile(r"\{ uint64_t ea = (.+?); uint32_t sh = \(uint32_t\)\(ea & 0xF\); uint8_t\* m = vm_base \+ \(uint32_t\)\(ea & ~0xFULL\); uint8_t\* d = \(uint8_t\*\)" + V +
                r"; for \(int i = 0; i < 16; i\+\+\) d\[i\] = \(\(uint32_t\)i >= 16u - sh\) \? m\[i - \(int\)\(16u - sh\)\] : 0; \}"), r"nx_lvrx(&ctx->vr[\2], \1);"),
    (re.compile(r"\{ uint8_t b = \(uint8_t\)(.+?); for \(int i = 0; i < 16; i\+\+\) \(\(uint8_t\*\)" + V + r"\)\[i\] = b \+ i; \}"), r"nx_lvs(&ctx->vr[\2], (uint8_t)\1);"),
]
LEFT = re.compile(r"for ?\(int i ?= ?0; ?i ?< ?16;")

def rewrite(files):
    done, left = [0] * len(RULES), 0
    for f in files:
        text = new = Path(f).read_text()
        for k, (rule, to) in enumerate(RULES):
            new, n = rule.subn(to, new)
            done[k] += n
        left += len(LEFT.findall(new))
        if new != text: Path(f).write_text(new)
    return done, left
