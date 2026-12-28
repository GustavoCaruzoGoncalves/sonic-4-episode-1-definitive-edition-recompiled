// NX_VMX_TEST=1: the NEON forms of nx_vmx.h against the lifter's loops, on this processor.
#include "nx_platform.h"
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
extern "C" uint8_t* vm_base;
#include "ppu_vmx.h"
#include "nx_vmx.h"
extern "C" void nx_vmx_test(void)
{
    if (!getenv("NX_VMX_TEST")) return;
    alignas(16) static uint8_t memory[256], r[4][16];
    uint8_t* const kept = vm_base;
    uint64_t seed = 88172645463325252ull;
    const auto next = [&] { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return seed; };
    unsigned bad[4] = {0}, n = 0;
    vm_base = memory;
    for (; n < 200000; ++n) {
        for (auto& row : r) for (auto& b : row) b = (uint8_t)next();
        for (auto& b : memory) b = (uint8_t)(b * 5 + 1 + n);
        uint8_t want[16], got[16];
        const unsigned da = next() & 3, a = next() & 3, b = next() & 3, c = next() & 3;
        for (int i = 0; i < 16; ++i) { const uint8_t s = r[c][i] & 31; want[i] = s < 16 ? r[a][s] : r[b][s - 16]; }
        nx_vperm(r[da], r[a], r[b], r[c]);                       // the result may replace an operand
        bad[0] += memcmp(want, r[da], 16) != 0;
        const uint64_t ea = next() % 224; const uint32_t sh = ea & 15; const uint8_t* m = memory + (ea & ~15ull);
        for (int i = 0; i < 16; ++i) want[i] = sh + (uint32_t)i < 16 ? m[sh + i] : 0;
        nx_lvlx(got, ea); bad[1] += memcmp(want, got, 16) != 0;
        for (int i = 0; i < 16; ++i) want[i] = (uint32_t)i >= 16u - sh ? m[i - (int)(16u - sh)] : 0;
        nx_lvrx(got, ea); bad[2] += memcmp(want, got, 16) != 0;
        const uint8_t first = (uint8_t)next();
        for (int i = 0; i < 16; ++i) want[i] = (uint8_t)(first + i);
        nx_lvs(got, first); bad[3] += memcmp(want, got, 16) != 0;
    }
    unsigned madd[2] = {0}, rounded = 0;
    static const uint32_t odd[] = { 0, 0x80000000u, 1, 0x807FFFFFu, 0x00800000u, 0x7F800000u, 0xFF800000u, 0x7FC00001u, 0xFF800001u, 0x7F7FFFFFu };
    for (unsigned i = 0; i < n; ++i) for (uint32_t nj : {0u, VMX_NJ}) {
        alignas(16) uint32_t in[3][4], want[4], got[4];
        for (auto& row : in) for (auto& w : row) { const uint64_t v = next(); w = __builtin_bswap32(v >> 60 ? (v >> 58 & 1 ? (uint32_t)v & 0x81FFFFFFu | 0x3F000000u * (v >> 57 & 1) : (uint32_t)v) : odd[v % 10]); }
        vmx_vmaddfp(want, in[0], in[1], in[2], nj);
        { const nx_vector_mode mode(nj); nx_vmaddfp(got, in[0], in[1], in[2], nj); }
        for (int k = 0; k < 4; ++k) if (want[k] != got[k]) { if (nj && (__builtin_bswap32(want[k]) & 0x7FFFFFFFu) == 0x00800000u && !(__builtin_bswap32(got[k]) & 0x7FFFFFFFu)) ++rounded; else ++madd[nj != 0]; }
    }
    vm_base = kept;
    fprintf(stderr, "[vmx-test] multiply-add in the processor's mode: %u wrong, with NJ %u wrong, %u at the edge of the smallest number\n", madd[0], madd[1], rounded);
    fprintf(stderr, "[vmx-test] %u cases: vperm %u lvlx %u lvrx %u lvs %u wrong\n", n, bad[0], bad[1], bad[2], bad[3]);
}
