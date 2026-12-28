/* Software S3TC (BC1/BC2/BC3) -> RGBA8 decoder for GPUs without
 * textureCompressionBC (Adreno 610, PowerVR GE8320). Runs on texture upload.
 * rsx_bc_decode_rgba8 gives exactly what rsx_bc_decode_scalar does (see
 * tests/test_rsx_bc_decode.c), only ever writes to dst, which may be uncached,
 * and returns the AND of all texels, R in the low byte. */
#ifndef RSX_BC_DECODE_H
#define RSX_BC_DECODE_H

#include "ps3emu/ps3types.h"
#include <string.h>

static inline void rsx_bc_color(const u8* p, int opaque4, u8 pal[4][4])
{
    const u32 c0 = (u32)p[0] | ((u32)p[1] << 8);
    const u32 c1 = (u32)p[2] | ((u32)p[3] << 8);
    const u32 r0 = ((c0 >> 11) & 31u), g0 = ((c0 >> 5) & 63u), b0 = (c0 & 31u);
    const u32 r1 = ((c1 >> 11) & 31u), g1 = ((c1 >> 5) & 63u), b1 = (c1 & 31u);
    pal[0][0] = (u8)((r0 << 3) | (r0 >> 2)); pal[0][1] = (u8)((g0 << 2) | (g0 >> 4));
    pal[0][2] = (u8)((b0 << 3) | (b0 >> 2)); pal[0][3] = 255u;
    pal[1][0] = (u8)((r1 << 3) | (r1 >> 2)); pal[1][1] = (u8)((g1 << 2) | (g1 >> 4));
    pal[1][2] = (u8)((b1 << 3) | (b1 >> 2)); pal[1][3] = 255u;
    if (opaque4 || c0 > c1) {
        for (int i = 0; i < 3; i++) {
            pal[2][i] = (u8)((2u * pal[0][i] + pal[1][i] + 1u) / 3u);
            pal[3][i] = (u8)((pal[0][i] + 2u * pal[1][i] + 1u) / 3u);
        }
        pal[2][3] = 255u; pal[3][3] = 255u;
    } else {
        for (int i = 0; i < 3; i++) {
            pal[2][i] = (u8)((pal[0][i] + pal[1][i]) >> 1);
            pal[3][i] = 0u;
        }
        pal[2][3] = 255u; pal[3][3] = 0u;
    }
}

static inline void rsx_bc_decode_scalar(u8 bc_mode, u32 w, u32 h, const u8* src, u32 row_bytes, u8* dst)
{
    const u32 bw = (w + 3u) / 4u, bh = (h + 3u) / 4u;
    const u32 bsize = (bc_mode == 1u) ? 8u : 16u;
    for (u32 by = 0; by < bh; by++) {
        const u8* row = src + (size_t)by * row_bytes;
        for (u32 bx = 0; bx < bw; bx++) {
            const u8* blk = row + (size_t)bx * bsize;
            u8 pal[4][4];
            const u8* cblk = (bc_mode == 1u) ? blk : (blk + 8);
            rsx_bc_color(cblk, bc_mode != 1u, pal);
            const u32 cbits = (u32)cblk[4] | ((u32)cblk[5] << 8) | ((u32)cblk[6] << 16) | ((u32)cblk[7] << 24);
            u8 apal[8];
            u64 abits = 0;
            if (bc_mode == 2u) {
                for (int i = 0; i < 8; i++) abits |= ((u64)blk[i]) << (i * 8);
            } else if (bc_mode == 3u) {
                const u32 a0 = blk[0], a1 = blk[1];
                apal[0] = (u8)a0; apal[1] = (u8)a1;
                if (a0 > a1) {
                    for (u32 i = 1; i <= 6; i++) apal[i + 1] = (u8)(((7u - i) * a0 + i * a1 + 3u) / 7u);
                } else {
                    for (u32 i = 1; i <= 4; i++) apal[i + 1] = (u8)(((5u - i) * a0 + i * a1 + 2u) / 5u);
                    apal[6] = 0u; apal[7] = 255u;
                }
                for (int i = 0; i < 6; i++) abits |= ((u64)blk[2 + i]) << (i * 8);
            }
            for (u32 py = 0; py < 4u; py++) {
                const u32 y = by * 4u + py;
                if (y >= h) break;
                u8* out = dst + ((size_t)y * w + bx * 4u) * 4u;
                for (u32 px = 0; px < 4u; px++) {
                    const u32 x = bx * 4u + px;
                    if (x >= w) break;
                    const u32 idx = py * 4u + px;
                    const u32 ci = (cbits >> (idx * 2u)) & 3u;
                    out[px * 4u + 0u] = pal[ci][0];
                    out[px * 4u + 1u] = pal[ci][1];
                    out[px * 4u + 2u] = pal[ci][2];
                    if (bc_mode == 1u) {
                        out[px * 4u + 3u] = pal[ci][3];
                    } else if (bc_mode == 2u) {
                        const u32 a4 = (u32)((abits >> (idx * 4u)) & 0xFu);
                        out[px * 4u + 3u] = (u8)((a4 << 4) | a4);
                    } else {
                        const u32 ai = (u32)((abits >> (idx * 3u)) & 7u);
                        out[px * 4u + 3u] = apal[ai];
                    }
                }
            }
        }
    }
}

static inline u32 rsx_bc_decode_checked(u8 bc_mode, u32 w, u32 h, const u8* src, u32 row_bytes, u8* dst)
{
    u32 all = 0xFFFFFFFFu;
    u8 row[4096 * 4 * 4];
    if (w > 4096u) { rsx_bc_decode_scalar(bc_mode, w, h, src, row_bytes, dst); return 0; }
    for (u32 y = 0; y < h; y += 4u) {
        const u32 n = h - y < 4u ? h - y : 4u;
        rsx_bc_decode_scalar(bc_mode, w, n, src + (size_t)(y / 4u) * row_bytes, row_bytes, row);
        for (u32 x = 0; x < w * n; x++) { u32 v; memcpy(&v, row + (size_t)x * 4u, 4); all &= v; }
        memcpy(dst + (size_t)y * w * 4u, row, (size_t)w * n * 4u);
    }
    return all;
}

#if defined(__ARM_NEON) && defined(__aarch64__)
#include <arm_neon.h>

/* The four texels of a row as byte indices into the 16-byte palette. */
static inline const uint8x16_t* rsx_bc_rows(void)
{
    static uint8x16_t rows[256];
    static int ready;
    if (!__atomic_load_n(&ready, __ATOMIC_ACQUIRE)) {
        for (u32 i = 0; i < 256u; i++) {
            u8 b[16];
            for (u32 k = 0; k < 16u; k++) b[k] = (u8)(((i >> (k / 4u * 2u)) & 3u) * 4u + (k & 3u));
            rows[i] = vld1q_u8(b);
        }
        __atomic_store_n(&ready, 1, __ATOMIC_RELEASE);
    }
    return rows;
}

static inline u32 rsx_bc_decode_rgba8(u8 bc_mode, u32 w, u32 h, const u8* src, u32 row_bytes, u8* dst)
{
    if ((w | h) & 3u) return rsx_bc_decode_checked(bc_mode, w, h, src, row_bytes, dst);
    const uint8x16_t* const rows = rsx_bc_rows();
    const u32 bsize = bc_mode == 1u ? 8u : 16u;
    const size_t pitch = (size_t)w * 4u;
    uint8x16_t all = vdupq_n_u8(255);
    const uint8x16_t colour = vreinterpretq_u8_u32(vdupq_n_u32(0x00FFFFFFu));
    for (u32 y = 0; y < h; y += 4u) {
        const u8* blk = src + (size_t)(y / 4u) * row_bytes;
        u8* out = dst + (size_t)y * pitch;
        for (u32 x = 0; x < w; x += 4u, blk += bsize, out += 16u) {
            const u8* const c = bc_mode == 1u ? blk : blk + 8;
            u8 pal[4][4];
            rsx_bc_color(c, bc_mode != 1u, pal);
            uint8x16_t p = vld1q_u8(&pal[0][0]);
            if (bc_mode == 1u) {
                for (u32 k = 0; k < 4u; k++) { const uint8x16_t v = vqtbl1q_u8(p, rows[c[4 + k]]); all = vandq_u8(all, v); vst1q_u8(out + k * pitch, v); }
                continue;
            }
            u8 a[16];
            if (bc_mode == 2u) {
                for (u32 k = 0; k < 8u; k++) { a[2u * k] = (u8)((blk[k] & 15u) * 17u); a[2u * k + 1u] = (u8)((blk[k] >> 4) * 17u); }
            } else {
                const u32 a0 = blk[0], a1 = blk[1];
                u8 ap[8] = { (u8)a0, (u8)a1 };
                if (a0 > a1) for (u32 i = 1; i <= 6u; i++) ap[i + 1] = (u8)(((7u - i) * a0 + i * a1 + 3u) / 7u);
                else { for (u32 i = 1; i <= 4u; i++) ap[i + 1] = (u8)(((5u - i) * a0 + i * a1 + 2u) / 5u); ap[7] = 255u; }
                u64 bits = 0;
                memcpy(&bits, blk + 2, 6);
                for (u32 k = 0; k < 16u; k++, bits >>= 3) a[k] = ap[bits & 7u];
            }
            p = vandq_u8(p, colour);
            for (u32 k = 0; k < 4u; k++) {
                u32 a4;
                memcpy(&a4, a + k * 4u, 4);
                const uint32x4_t wide = vmovl_u16(vget_low_u16(vmovl_u8(vcreate_u8(a4))));
                const uint8x16_t v = vorrq_u8(vqtbl1q_u8(p, rows[c[4 + k]]), vreinterpretq_u8_u32(vshlq_n_u32(wide, 24)));
                all = vandq_u8(all, v);
                vst1q_u8(out + k * pitch, v);
            }
        }
    }
    u32 a4[4];
    vst1q_u32(a4, vreinterpretq_u32_u8(all));
    return a4[0] & a4[1] & a4[2] & a4[3];
}
#else
static inline u32 rsx_bc_decode_rgba8(u8 bc_mode, u32 w, u32 h, const u8* src, u32 row_bytes, u8* dst)
{
    return rsx_bc_decode_checked(bc_mode, w, h, src, row_bytes, dst);
}
#endif

#endif
