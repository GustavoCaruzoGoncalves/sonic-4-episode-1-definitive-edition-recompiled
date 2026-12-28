/* nx_dispatch_run.h against one command at a time: the whole state, and what the sink was told. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rsx_dispatch.h"
#include "nx_dispatch_run.h"
static rsx_dispatch a, b, *now;
static uint64_t heard[2], seed = 88172645463325252ull;
static uint64_t next(void) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return seed; }
static void hear(uint64_t what) { uint64_t* h = &heard[now == &b]; *h = (*h ^ what) * 1099511628211ull; for (int i = 0; i < 8; i++) *h = (*h ^ now->constants[i][i & 3]) * 1099511628211ull; }
static void begin(void* u, const rsx_dispatch* r, u32 p) { hear(1ull << 40 | p); }
static void end(void* u, const rsx_dispatch* r) { hear(2ull << 40); }
static void arrays(void* u, const rsx_dispatch* r, u32 f, u32 n) { hear(3ull << 40 | (uint64_t)f << 8 | n); }
static void indices(void* u, const rsx_dispatch* r, u32 f, u32 n) { hear(4ull << 40 | (uint64_t)f << 8 | n); }
static void inlined(void* u, const rsx_dispatch* r, const u8* p, u32 n) { hear(5ull << 40 | n); }
static void vertex(void* u, const rsx_dispatch* r) { hear(6ull << 40); }
static void clear(void* u, const rsx_dispatch* r, u32 m) { hear(7ull << 40 | m); }
static void general(u32 m, u32 arg) { hear((uint64_t)m << 32 | arg | 1ull << 60 | (uint64_t)(now->regs[m / 4] != arg) << 61); rsx_dispatch_method(now, m, arg); }
int main(void)
{
    a.sink.begin = begin; a.sink.end = end; a.sink.draw_arrays = arrays; a.sink.draw_index_array = indices;
    a.sink.inline_array = inlined; a.sink.immediate_vertex = vertex; a.sink.clear = clear;
    b = a;
    static const u32 favourites[] = { 0x1EFC, 0x1EFC, 0x1EFC, 0x1F00, 0x1E9C, 0x0B80, 0x0B80, 0x0B90, 0x1A00, 0x1808, 0x1814, 0x1740, 0x1680, 0x1D90, 0x1C00, 0x0A20 };
    unsigned bad = 0, taken = 0, n;
    for (n = 0; n < 300000 && bad < 5; n++) {
        u8 words[80 * 4];
        const u32 m = (next() % 2 ? favourites[next() % (sizeof favourites / 4)] : (u32)next() & 0x1FFC), count = 1 + next() % (next() % 2 ? 36 : 6);
        for (u32 i = 0; i < count; i++) {
            u32 w = (u32)next();
            if (m + i * 4 == 0x1EFC || m + i * 4 == 0x1E9C) w = next() % 16 ? w % 540 : w;
            if (m + i * 4 == 0x1808) w &= 15;
            w = __builtin_bswap32(w); memcpy(words + i * 4, &w, 4);
        }
        now = &a;
        for (u32 i = 0; i < count && m + i * 4 < 0x2000; i++) { const u32 q = m + i * 4, arg = nx_run_word(words + i * 4); if (s_nx_run[q / 4] == NX_RUN_ACTS) general(q, arg); else rsx_dispatch_method(&a, q, arg); }
        now = &b;
        u32 fits = count; while (m + fits * 4 > 0x2000) fits--;
        taken += nx_dispatch_run(&b, m, words, fits, general);
        if (next() % 3 == 0) { static u8 copy[RSX_DSP_NUM_CONSTANTS * 16]; nx_constants_copy(copy, &b); bad += memcmp(copy, b.constants, sizeof copy) != 0; }
        if (n % 64 == 0 || n < 2000) bad += memcmp(&a, &b, sizeof a) != 0;
        bad += heard[0] != heard[1];
    }
    bad += memcmp(&a, &b, sizeof a) != 0;
    printf("command runs: %u, %u taken, %u wrong\n", n, taken, bad);
    return bad != 0;
}
