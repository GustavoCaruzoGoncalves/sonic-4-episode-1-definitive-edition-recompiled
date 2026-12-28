/* The host's leaves against the generated functions they stand in for, on random and special input. */
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cmath>
#if defined(__aarch64__)
#include <arm_neon.h>
#else
#include <immintrin.h>
#endif
#include "ppu_vmx.h"
#include "fp.h"
alignas(128) static uint8_t mem[1 << 22]; static uint8_t* const vm_base = mem; static uint8_t* const nx_vb = mem; static uint8_t* const nx_vb_final = mem;
static unsigned char coh[1 << 22]; static const unsigned char* const nx_coh_final = coh;
struct ppu_context { alignas(16) uint8_t vr[32][16]; uint32_t cr, vscr; uint64_t thread_id; };
extern "C" { uint32_t ppu_hle_inject_base = 0x20000000; }
#define PPU_MM_SNAP
#define PPU_SCHEDULE(c) ((void)0)
#define NX_SCHEDULE_HERE(c) ((void)0)
#define PPU_CR_ORIG(...)
#define PPU_CR_BIT(n, b) ((_cr##n >> (b)) & 1u)
#define PPU_CR_LOAD(n) 0u
#define PPU_CR_STORE(...) ((void)0)
static inline uint64_t ppc_rldicl(uint64_t v, int s, int m) { if (s) v = v << s | v >> (64 - s); return v & (~0ull >> m); }
static inline uint64_t ppc_rldicr(uint64_t v, int s, int m) { if (s) v = v << s | v >> (64 - s); return v & (~0ull << (63 - m)); }
template<class T> static T be(uint64_t a) { T v; memcpy(&v, mem + (uint32_t)a, sizeof v); if constexpr (sizeof v == 8) return __builtin_bswap64(v); else if constexpr (sizeof v == 4) return __builtin_bswap32(v); else if constexpr (sizeof v == 2) return __builtin_bswap16(v); else return v; }
template<class T> static void wr(uint64_t a, T v) { if constexpr (sizeof v == 8) v = __builtin_bswap64(v); else if constexpr (sizeof v == 4) v = __builtin_bswap32(v); else if constexpr (sizeof v == 2) v = __builtin_bswap16(v); memcpy(mem + (uint32_t)a, &v, sizeof v); }
#define ACC(W, T) static inline T vm_read##W(uint64_t a) { return be<T>(a); } static inline T nx_dld##W(uint64_t a) { return be<T>(a); } static inline T nx_gld##W(uint8_t*, uint32_t, uint64_t a) { return be<T>(a); } static inline T nx_sld##W(uint8_t*, uint64_t a) { return be<T>(a); } \
  static inline void vm_write##W(uint64_t a, T v) { wr<T>(a, v); } static inline void nx_ost##W(uint64_t a, T v) { wr<T>(a, v); } static inline void ppu_fx_gst##W(uint8_t*, uint32_t, uint64_t a, T v) { wr<T>(a, v); }
ACC(8, uint8_t) ACC(16, uint16_t) ACC(32, uint32_t) ACC(64, uint64_t)
static inline uint32_t nx_ref32(uint64_t a) { return be<uint32_t>(a); } static inline uint64_t ppu_fx_ld32(uint64_t a) { return be<uint32_t>(a); }
static inline uint8_t* nx_wr(uint64_t a, uint32_t) { return mem + (uint32_t)a; } static inline uint8_t* nx_rd(uint64_t a, uint32_t) { return mem + (uint32_t)a; }
static inline void vm_raw_ld16(void* d, uint64_t a) { memcpy(d, mem + (uint32_t)a, 16); } static inline void vm_raw_st16(uint64_t a, const void* s) { memcpy(mem + (uint32_t)a, s, 16); }
static inline void ppu_vstu4(void* d, const uint32_t* v) { for (int i = 0; i < 4; i++) vmx_sw((uint8_t*)d, i, v[i]); }
#include "orig.inc"
#include "key.inc"
#include "copy.inc"
#include "nx_leaves.h"
static uint64_t s = 88172645463325252ull; static uint64_t rnd() { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return s; }
static uint32_t pick(int m)
{
    static const uint32_t sp[] = { 0, 0x80000000, 0x7F800000, 0xFF800000, 0x7FC00000, 0xFFC00000, 0x7F800001, 0xFF812345, 1, 0x80000001, 0x007FFFFF, 0x00800000, 0x7F7FFFFF, 0xFF7FFFFF, 0x3F800000, 0xBF800000, 0x1F800000, 0x20000000, 0x5F800000 };
    if (m == 0) return (uint32_t)rnd(); if (m == 1) return rnd() % 3 ? sp[rnd() % 19] : (uint32_t)rnd();
    float f = (float)((int64_t)(rnd() % 2000001) - 1000000) / (m == 2 ? 250000.f : 1e6f); if (rnd() % 5 == 0) f = 0; uint32_t u; memcpy(&u, &f, 4); return u;
}
int main(int c, char** v)
{
    { FILE* f = fopen(c > 2 ? v[2] : "research-native/table.bin", "rb"); if (!f || fread(mem + 0x258B30, 1, 0x228, f) != 0x228) { puts("no table"); return 2; } fclose(f); }
    const long n = c > 1 ? atol(v[1]) : 2000000; static ppu_context x; x.thread_id = 3; long bad[3] = {}, done = 0;
    for (long i = 0; i < n; i++) {
        for (int k = 0; k < 12; k++) wr<uint32_t>(0x1000 + 4 * k, pick(i & 3));
        x.vscr = 0; const double a = fn_0016DFA0(&x, 0x8000, 0x1000), b = nx_matrix_scale(mem + 0x1000); bad[0] += memcmp(&a, &b, 8) != 0;
    }
    for (long i = 0; i < n; i++) {
        if (i & 3) for (int k = 0; k < 46; k++) wr<uint32_t>(0x1000 + 4 * k, (i & 3) == 1 ? (uint32_t)rnd() : (uint32_t)(rnd() % 8) - 3);
        else if (i & 4) mem[0x1000 + rnd() % 184] ^= 1 << rnd() % 8;
        x.thread_id = 1 + (i >> 3) % 3; fn_00169148(&x, 0x2000, 0x1000); nx_material_key(&x, 0x2010, 0x1000); bad[1] += memcmp(mem + 0x2000, mem + 0x2010, 16) != 0;
    }
    static uint8_t was[0x6000], want[0x6000]; static const uint32_t sizes[] = { 76, 512, 64, 184, 240 };
    for (long i = 0; i < n / 8; i++) {
        const uint32_t len = i & 1 ? sizes[rnd() % 5] : rnd() % (i & 2 ? 40 : 4000), d = 0x10000 + rnd() % 0x2000, f = i & 4 ? d - 64 + rnd() % 128 : 0x10000 + rnd() % 0x2000;
        for (int k = 0; k < 64; k++) mem[0x10000 + rnd() % 0x6000] = (uint8_t)rnd();
        coh[(0x10000 >> 10) + rnd() % 12] = rnd() % 4 ? 0 : 1u << rnd() % 8;
        memcpy(was, mem + 0x10000, sizeof was); const uint64_t r = fn_00216F74(&x, d, f, len); memcpy(want, mem + 0x10000, sizeof was);
        memcpy(mem + 0x10000, was, sizeof was); uint64_t q = (uint32_t)d;
        if (nx_copy(d, f, len)) done++; else q = fn_00216F74(&x, d, f, len);
        bad[2] += q != r || memcmp(mem + 0x10000, want, sizeof want) != 0;
    }
    printf("scale %ld of %ld different, key %ld of %ld, copy %ld of %ld (%ld by the host)\n", bad[0], n, bad[1], n, bad[2], n / 8, done);
    return bad[0] || bad[1] || bad[2];
}
