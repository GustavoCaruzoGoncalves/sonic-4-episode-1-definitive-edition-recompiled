"""Keep SPU registers in vector registers. The helpers take and return u128, a union, which the
C calling convention passes as two general registers. Even inlined, values that live across a
loop or a branch stayed in that form: two thirds of the hottest routine was moving halves
between general registers, vector registers and the stack. Each helper gets a twin that takes
vectors, and a macro with its own name that the translated code uses instead. The operation
itself is still the helper's."""
import re
from pathlib import Path

HEAD = """#pragma once
#include "spu_context.h"
#include "{helpers}"
#include "spu_region.h"
#include "nx_spu_lanes.h"
#include <arm_neon.h>
#define NXV(x) ({{ const u128 _nx = (x); vld1q_u8(_nx._u8); }})
#define NXU(v) ({{ u128 _nx; vst1q_u8(_nx._u8, (v)); _nx; }})
#define NX_TWIN static inline __attribute__((always_inline, unused))
"""
TAIL = """
extern void spu_wrch(spu_context* ctx, uint32_t channel, u128 value);
/* These channels only keep the value for the command that follows (spu_wrch in spu_channels.c). */
static inline __attribute__((always_inline)) void nx_spu_wrch(spu_context* ctx, uint32_t channel, u128 value)
{
    const uint32_t v = value._u32[0];
    switch (channel) {
    case MFC_LSA:       ctx->mfc_lsa = v;         return;
    case MFC_EAH:       ctx->mfc_eah = v;         return;
    case MFC_EAL:       ctx->mfc_eal = v;         return;
    case MFC_Size:      ctx->mfc_size = v;        return;
    case MFC_TagID:     ctx->mfc_tag = v & 0x1F;  return;
    case MFC_WrTagMask: ctx->mfc_tag_mask = v;    return;
    default:            spu_wrch(ctx, channel, value);
    }
}
#undef spu_region_read128
#define spu_region_read128(ctx, LSA) NXU(vrev32q_u8(vld1q_u8(_ls + ((LSA) & (SPU_LS_MASK & ~0xFu)))))
#define spu_region_store(p, v) vst1q_u8((p), vrev32q_u8(NXV(v)))
"""
def header(helpers, sources, out):
    used = set()
    for s in sources: used |= set(re.findall(r"= (spu_\w+)\(", Path(s).read_text()))
    text, made = Path(helpers).read_text(), []
    lines = [HEAD.format(helpers=helpers)]
    for name in sorted(used):
        m = re.search(r"\bu128 " + name + r"\(((?:u128|int|int32_t|uint32_t) \w+(?:, *(?:u128|int|int32_t|uint32_t) \w+)*)\)", text)
        dp = re.search(r"SPU__DP_RN([123])\(" + name + r"\)", text)
        if dp: params = [("u128", x) for x in "abc"[:int(dp[1])]]
        elif m: params = [tuple(p.split()) for p in re.split(r", *", m[1])]
        else: continue
        if not any(t == "u128" for t, _ in params) and name not in ("spu_il", "spu_ila", "spu_ilhu", "spu_ilh", "spu_link", "spu_fsmbi"): continue
        made.append(name)
        sig = ", ".join(("uint8x16_t " if t == "u128" else t + " ") + n for t, n in params)
        call = ", ".join(f"NXU({n})" if t == "u128" else n for t, n in params)
        lines.append(f"NX_TWIN uint8x16_t {name}__v({sig}) {{ return NXV({name}({call})); }}\n")
    for name in made:
        m = re.search(r"uint8x16_t " + name + r"__v\((.*?)\)", "".join(lines))
        ps = [p.split() for p in m[1].split(", ")]
        lines.append(f"#define {name}({', '.join(n for _, n in ps)}) NXU({name}__v({', '.join(f'NXV({n})' if t == 'uint8x16_t' else f'({n})' for t, n in ps)}))\n")
    Path(out).write_text("".join(lines) + TAIL)
    return made, sorted(used - set(made))
