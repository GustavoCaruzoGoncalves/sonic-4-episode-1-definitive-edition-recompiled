// Consumer of the native command list, inside the engine's copy. Included after nr_direct.inc's sink_end is known.
#include "nr_list.h"
extern u32 nr_io_to_ea(u32 io);
static rsx_dispatch nr_N; static int nr_cover; static u64 nr_H; static u32 nr_vp_at, nr_vp_n, nr_vp_frame, nr_vp_serial;
 static int nr_state_reg(u32 m)
{   // keeps a value and is the same for every mesh of a material
    return m >= 0x180 && m < 0x2000 && m != 0x1808 && m != 0x1814 && m != 0x1824 && m != 0x1818 && m != 0x1714 && m != 0x1710 && m != 0x1D94 && m != 0x1FD8 && m != 0x1800 && m != 0x17C8 && m != 0x1E9C && m != 0x1EFC &&
           !(m >= 0x1F00 && m < 0x1F80) && !(m >= 0xB80 && m < 0xC00) && !(m >= 0x1D6C && m < 0x1D78) && !(m >= 0x1680 && m < 0x16C0) && m != 0x181C && m != 0x1738 && m != 0x173C && m != 0x1D8C;     // 1D8C: the clear value, which a flip resets without a command
}
static u64 nr_mix(u64 a, u64 v) { u64 x = (a << 32 | v) + 0x9E3779B97F4A7C15ull; x = (x ^ x >> 30) * 0xBF58476D1CE4E5B9ull; x = (x ^ x >> 27) * 0x94D049BB133111EBull; return x ^ x >> 31; }
static void nr_note(u32 m, u32 v) { if (nr_state_reg(m)) nr_H ^= nr_mix(m, g.rsx.regs[m >> 2]) ^ nr_mix(m, v); }
static u32 nr_gbe(u32 a) { u32 v; memcpy(&v, vm_base + a, 4); return __builtin_bswap32(v); }
// Every command that still comes through the queue, before the engine sees it.
static void nr_queue_run(u32 subch, u32 method, u32 type, const u8* p, u32 count)
{
    if (nr_cover) return;
    for (u32 i = 0; i < count; i++) {
        const u32 m = (type == 0 ? method + i * 4 : method) & 0x1FFC; u32 v; memcpy(&v, p + 4 * i, 4); v = __builtin_bswap32(v);
        if (nr_on == 8) rsx_dispatch_method(&nr_N, m, v);
        else if (m >= 0xB80 && m < 0xC00) { nr_vp_at = 0; nr_vp_n = ++nr_vp_serial; }
        else if (nr_hash_ok) { if (count == 1 || type) { nr_note(m, v); } else if (nr_state_reg(m)) nr_H ^= nr_mix(m, g.rsx.regs[m >> 2]) ^ nr_mix(m, v); }
    }
    (void)subch;
}
static void nr_reg(u32 m, u32 v)
{
    if (nr_on == 8) { rsx_dispatch_method(&nr_N, m, v); return; }
    if (g.rsx.regs[m >> 2] == v && g.rsx.seen[m >> 2]) return;
    nr_note(m, v); rsx_draw_engine_method(m, v);
}
static void nr_consts(u32 s, const u8* p, u32 n, int ring, u32 at)
{
    for (u32 i = 0; i < n && s + i < RSX_DSP_NUM_CONSTANTS; i++) {
        u32 v[4]; if (ring) for (u32 k = 0; k < 4; k++) v[k] = __builtin_bswap32(nr_data[(at + 4 * i + k) & (NR_WORDS - 1)]); else for (u32 k = 0; k < 4; k++) v[k] = nr_gbe((u32)(p - vm_base) + 16 * i + 4 * k);
        rsx_dispatch* const r = nr_on == 8 ? &nr_N : &g.rsx;
        if (!memcmp(r->constants[s + i], v, 16)) continue;
        memcpy(r->constants[s + i], v, 16); if (nr_on != 8) s_const_blocks |= 1u << ((s + i) >> 5);
    }
}
static void nr_vertex_block(u32 at, u32 n)
{
    const int same = at == nr_vp_at && n == nr_vp_n && nr_vp_frame == g.frames && nr_on != 8; rsx_dispatch* const r = nr_on == 8 ? &nr_N : &g.rsx;
    for (u32 a = at; a < at + n;) {
        const u32 h = nr_gbe(a), c = h >> 18 & 0x7FF, m = h & 0x1FFC; a += 4;
        if (m == 0x1EFC) { const u32 s = nr_gbe(a); nr_consts(s, vm_base + a + 4, (c - 1) / 4, 0, 0); }
        else if (m == 0x1E9C || (m >= 0xB80 && m < 0xC00)) { if (!same) for (u32 i = 0; i < c; i++) { if (r == &g.rsx) rsx_draw_engine_method(m + 4 * i, nr_gbe(a + 4 * i)); else rsx_dispatch_method(r, m + 4 * i, nr_gbe(a + 4 * i)); } }
        else for (u32 i = 0; i < c; i++) nr_reg(m + 4 * i, nr_gbe(a + 4 * i));
        a += 4 * c;
    }
    nr_vp_at = at; nr_vp_n = n; nr_vp_frame = g.frames;
}
static void nr_batches(u32 count, u32 lead, void (*f)(u32, u32))
{
    u32 b = 0; if (lead && lead < count) { f(0, lead); b = lead; }
    for (; b < count; b += 256) f(b, count - b < 256 ? count - b : 256);
}
static void nr_batch_draw(u32 first, u32 n) { rsx_draw_engine_method(0x1824, (n - 1) << 24 | first); }
static u32 nr_xdraw[3 + ENG_MAX_BATCHES * 2]; static void nr_batch_check(u32 first, u32 n) { u32* k = &nr_xdraw[1]; if (*k < ENG_MAX_BATCHES) { nr_xdraw[3 + 2 * *k] = first; nr_xdraw[4 + 2 * *k] = n; (*k)++; } }
static void nr_drawn_ok(u32 prim);
static void nr_wrong(int what, const char* name, u32 a, u32 got, u32 want) { nr_lc[what]++; static u32 logs; if (logs++ < 60) fprintf(stderr, "[nl] %s %X native %08X rsx %08X frame %u\n", name, a, got, want, cellGcm_flip_request_count()); }
static void nr_check_state(void)                         // check mode, after each covered call: both states must be the same
{
    nr_lc[0]++;
    for (u32 m = 0x180; m < 0x2000; m += 4) if (nr_state_reg(m) || (m >= 0x1680 && m < 0x16C0) || m == 0x181C || m == 0x1738 || m == 0x173C) if (nr_N.regs[m >> 2] != g.rsx.regs[m >> 2]) { nr_wrong(1, "register", m, nr_N.regs[m >> 2], g.rsx.regs[m >> 2]); nr_N.regs[m >> 2] = g.rsx.regs[m >> 2]; }
    if (memcmp(nr_N.constants, g.rsx.constants, sizeof g.rsx.constants)) { nr_wrong(2, "constants", 0, 0, 0); memcpy(nr_N.constants, g.rsx.constants, sizeof g.rsx.constants); }
    if (memcmp(nr_N.vp, g.rsx.vp, sizeof g.rsx.vp)) { nr_wrong(3, "vertex program", 0, 0, 0); memcpy(nr_N.vp, g.rsx.vp, sizeof g.rsx.vp); }
}
static void nr_drawn_ok(u32 prim)                        // the draw the RSX way was still the last one
{
    if (nr_sdraw[0] != prim || dc.n_idx != nr_xdraw[1]) { nr_wrong(6, "draw", dc.n_idx, nr_xdraw[1], nr_sdraw[0]); return; }
    for (u32 i = 0; i < dc.n_idx; i++) if (dc.idx[i].first != nr_xdraw[3 + 2 * i] || dc.idx[i].count != nr_xdraw[4 + 2 * i]) { nr_wrong(6, "batch", i, nr_xdraw[3 + 2 * i], dc.idx[i].first); return; }
}
int nr_play(u32 method, u32 value)                       // from the queue's reader; 1 when the word was a marker
{
    if (method != NR_M_PLAY && method != NR_M_COVER) return 0;
    // The queue's reader can lose its way and read old words again. An old marker is behind what was played: no list is that long.
    if (method == NR_M_PLAY && ((value - nr_play_w) & 0xFFFFFF) > NR_WORDS) { static int logs; if (logs++ < 4) fprintf(stderr, "[native draw] old marker passed over\n"); nr_cover = 0; return 1; }
    if (nr_on < 7 || !g.ready) { if (method == NR_M_PLAY) __atomic_store_n(&nr_play_w, nr_play_w + ((value - nr_play_w) & 0xFFFFFF), __ATOMIC_RELEASE); return 1; }
    if (method == NR_M_COVER) { static int first = 1; if (first) { first = 0; memcpy(nr_N.regs, g.rsx.regs, sizeof g.rsx.regs); memcpy(nr_N.seen, g.rsx.seen, sizeof g.rsx.seen); memcpy(nr_N.constants, g.rsx.constants, sizeof g.rsx.constants); memcpy(nr_N.vp, g.rsx.vp, sizeof g.rsx.vp); } nr_cover = 1; return 1; }
    nr_cover = 0; nr_pf[g.frames & 1] = g.frames + 1;
    if (!nr_hash_ok && nr_on != 8) { nr_H = 0; for (u32 m = 0x180; m < 0x2000; m += 4) if (nr_state_reg(m)) nr_H ^= nr_mix(m, g.rsx.regs[m >> 2]); nr_hash_ok = 1; nr_vp_at = 0; nr_vp_n = ++nr_vp_serial; }
    __atomic_thread_fence(__ATOMIC_ACQUIRE); u32 a = nr_play_w; const u32 z = a + ((value - a) & 0xFFFFFF);
#define W_(i) nr_data[(i) & (NR_WORDS - 1)]
    while (a != z) {
        const u32 t = W_(a); a++; nr_lc[4]++;
        switch (t >> 28) {
        case 0: nr_reg(t & 0x1FFC, W_(a)); a++; break;
        case 1: { const u32 n = t >> 12 & 0xFFFF; nr_consts(t & 0xFFF, NULL, n, 1, a); a += 4 * n; break; }
        case 3: nr_vertex_block(W_(a), W_(a + 1)); a += 2; break;
        case 4: { const nr_regs* l = &nr_lists[t & 0xFFFF]; for (u32 i = 0; i < l->n; i++) nr_reg(l->rv[2 * i], l->rv[2 * i + 1]); break; }
        case 6: { const u32 n = t & 0xFFFF, loc = W_(a);     // constants inside the fragment program, in its own memory
            for (u32 i = 0; i < n; i++) { const u32 o = W_(a + 5 + i), io = (o & ~63u) + (o & 15u) * 4u, at = loc ? nr_io_to_ea(io) : 0xC0000000u + io; if (!at) { nr_lc[5]++; continue; }
                for (u32 k = 0; k < 4; k++) { const u32 v = W_(a + 1 + k), x = v << 16 | v >> 16; if (nr_on == 8) { if (nr_gbe(at + 4 * k) != x) nr_wrong(6, "pixel constant", at, x, nr_gbe(at + 4 * k)); } else { const u32 s = __builtin_bswap32(x); memcpy(vm_base + at + 4 * k, &s, 4); } } }
            a += 5 + n; break; }
        case 5: { const u32 prim = t & 0xFFFF, count = W_(a + 1), lead = W_(a + 2); a += 3; nr_lc[7]++;
            if (nr_on == 8) { nr_xdraw[0] = prim; nr_xdraw[1] = nr_xdraw[2] = 0; nr_batches(count, lead, nr_batch_check); nr_drawn_ok(prim); break; }
            nr_last = NR_BY_MESH; nr_material = nr_H ^ nr_mix(1u << 20 | nr_vp_n, nr_vp_at);
            rsx_draw_engine_method(0x1808, prim); nr_batches(count, lead, nr_batch_draw); rsx_draw_engine_method(0x1808, 0); nr_last = 0; break; }
        default: fprintf(stderr, "[nl] broken list at %u: %08X\n", a - 1, t); abort();
        }
    }
    __atomic_store_n(&nr_play_w, z, __ATOMIC_RELEASE);
    if (nr_on == 8) nr_check_state();
    return 1;
}
