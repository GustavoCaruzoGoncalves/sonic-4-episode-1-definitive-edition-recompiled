/* Change detection for the renderer: has this texture, vertex range or shader changed since
 * the last draw? The values live in memory only, so they may differ from other platforms'.
 * The originals multiply once per 8 bytes (or per byte), each step waiting for the one before.
 * Here one AES round takes 16 bytes and four run side by side. Not a cryptographic hash. */
#pragma once
#include <arm_neon.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct { uint8x16_t s[4]; } nx_hash;
#define NX_HASH_STEP(S, V) vaesmcq_u8(vaeseq_u8((S), (V)))
static inline uint8x16_t nx_hash_two(uint64_t lo, uint64_t hi) { return vreinterpretq_u8_u64(vcombine_u64(vcreate_u64(lo), vcreate_u64(hi))); }
static inline nx_hash nx_hash_begin(uint64_t lo, uint64_t hi)
{
    const uint8x16_t k = nx_hash_two(lo, hi);
    nx_hash h = {{ veorq_u8(k, nx_hash_two(0x243F6A8885A308D3ull, 0x13198A2E03707344ull)), veorq_u8(k, nx_hash_two(0xA4093822299F31D0ull, 0x082EFA98EC4E6C89ull)),
                   veorq_u8(k, nx_hash_two(0x452821E638D01377ull, 0xBE5466CF34E90C6Cull)), veorq_u8(k, nx_hash_two(0xC0AC29B7C97C50DDull, 0x3F84D5B5B5470917ull)) }};
    return h;
}
static inline void nx_hash_line(nx_hash* h, const uint8_t* p)
{
    h->s[0] = NX_HASH_STEP(h->s[0], vld1q_u8(p));
    h->s[1] = NX_HASH_STEP(h->s[1], vld1q_u8(p + 16));
    h->s[2] = NX_HASH_STEP(h->s[2], vld1q_u8(p + 32));
    h->s[3] = NX_HASH_STEP(h->s[3], vld1q_u8(p + 48));
}
static inline void nx_hash_add(nx_hash* h, const uint8_t* p, size_t n)
{
    nx_hash a = *h;
    const size_t length = n;
    for (; n >= 64; p += 64, n -= 64) {
        if (n >= 384) __builtin_prefetch(p + 320);
        nx_hash_line(&a, p);
    }
    for (; n >= 16; p += 16, n -= 16) a.s[0] = NX_HASH_STEP(a.s[0], vld1q_u8(p));
    if (n) {
        uint8_t tail[16] = {0};
        memcpy(tail, p, n);
        a.s[1] = NX_HASH_STEP(a.s[1], vld1q_u8(tail));
    }
    a.s[2] = NX_HASH_STEP(a.s[2], nx_hash_two(length, 0));
    *h = a;
}
static inline uint8x16_t nx_hash_end(nx_hash h)
{
    const uint8x16_t k = nx_hash_two(0x9216D5D98979FB1Bull, 0xD1310BA698DFB5ACull);
    uint8x16_t x = NX_HASH_STEP(h.s[0], h.s[1]), y = NX_HASH_STEP(h.s[2], h.s[3]);
    x = NX_HASH_STEP(NX_HASH_STEP(x, k), y);
    return NX_HASH_STEP(NX_HASH_STEP(NX_HASH_STEP(x, k), k), k);
}
static inline uint64_t nx_hash_end64(nx_hash h) { return vgetq_lane_u64(vreinterpretq_u64_u8(nx_hash_end(h)), 0); }
/* Eight bytes at a time, for the few words of a pipeline's state. */
static inline uint64_t nx_hash_words(const void* data, uint32_t n, uint64_t hash)
{
    const uint8_t* p = (const uint8_t*)data;
    uint32_t i = 0;
    for (; i + 8 <= n; i += 8) { uint64_t w; memcpy(&w, p + i, 8); hash = (hash ^ w) * 1099511628211ull; hash ^= hash >> 32; }
    if (i + 4 <= n) { uint32_t w; memcpy(&w, p + i, 4); hash = (hash ^ w) * 1099511628211ull; hash ^= hash >> 32; i += 4; }
    for (; i < n; i++) hash = (hash ^ p[i]) * 1099511628211ull;
    return hash;
}
