/* What vmx_neon.py puts in place of the lifter's loops over bytes. */
#pragma once
#include <arm_neon.h>
#include <stdint.h>
#define NX_VMX static inline __attribute__((always_inline))
NX_VMX uint8x16_t nx_iota(void) { return vcombine_u8(vcreate_u8(0x0706050403020100ull), vcreate_u8(0x0F0E0D0C0B0A0908ull)); }
NX_VMX void nx_vperm(void* d, const void* a, const void* b, const void* c)
{
    const uint8x16x2_t t = { { vld1q_u8((const uint8_t*)a), vld1q_u8((const uint8_t*)b) } };
    vst1q_u8((uint8_t*)d, vqtbl2q_u8(t, vandq_u8(vld1q_u8((const uint8_t*)c), vdupq_n_u8(31))));
}
/* An index past the table gives 0, which is what both loads want for the bytes outside. */
NX_VMX void nx_lvlx(void* d, uint64_t ea) { vst1q_u8((uint8_t*)d, vqtbl1q_u8(vld1q_u8(vm_base + (uint32_t)(ea & ~0xFULL)), vaddq_u8(nx_iota(), vdupq_n_u8((uint8_t)(ea & 15))))); }
NX_VMX void nx_lvrx(void* d, uint64_t ea) { vst1q_u8((uint8_t*)d, vqtbl1q_u8(vld1q_u8(vm_base + (uint32_t)(ea & ~0xFULL)), vaddq_u8(nx_iota(), vdupq_n_u8((uint8_t)((ea & 15) + 240))))); }
NX_VMX void nx_lvs(void* d, uint8_t first) { vst1q_u8((uint8_t*)d, vaddq_u8(nx_iota(), vdupq_n_u8(first))); }
/* vector_leaves.py. The processor answers every NaN with 7FC00000 (DN), and where the game has
 * set the non-Java bit takes denormal operands and results for zeros of the same sign (FZ):
 * what vmx_vmaddfp does by hand. The game leaves that bit clear, and denormals stay. With FZ
 * one case differs, by the last bit of the smallest normal number: a result just below it that
 * rounds up to it is a zero here, as on the original processor. */
struct nx_vector_mode {
    uint64_t kept;
    explicit nx_vector_mode(uint32_t vscr) { __asm__ volatile("mrs %0, fpcr" : "=r"(kept)); set((kept & ~(1ull << 24)) | (vscr & 0x10000u /* VMX_NJ */ ? 1ull << 24 : 0) | 1ull << 25); }
    ~nx_vector_mode() { set(kept); }
    nx_vector_mode(const nx_vector_mode&) = delete;
    static void set(uint64_t v) { __asm__ volatile("msr fpcr, %0" :: "r"(v) : "memory"); }
};
static inline __attribute__((always_inline)) void nx_vmaddfp(void* d, const void* a, const void* b, const void* c, uint32_t)
{
    const float32x4_t x = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8((const uint8_t*)a)));
    const float32x4_t y = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8((const uint8_t*)b)));
    const float32x4_t z = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8((const uint8_t*)c)));
    vst1q_u8((uint8_t*)d, vrev32q_u8(vreinterpretq_u8_f32(vfmaq_f32(y, x, z))));
}

/* A guest quadword in one piece. The lifter moves it as two halves; read back whole a moment
 * later, the way every vector instruction does, two halves cannot be forwarded from the store
 * buffer and the Cortex-A57 waits for the cache. The processor still treats an aligned
 * quadword as two single doublewords, which is all the lifter's form promises. */
static inline __attribute__((always_inline)) void nx_ld16(void* d, uint64_t ea) { vst1q_u8((uint8_t*)d, vld1q_u8(vm_base + (uint32_t)ea)); }
static inline __attribute__((always_inline)) void nx_st16(uint64_t ea, const void* s) { vst1q_u8(vm_base + (uint32_t)ea, vld1q_u8((const uint8_t*)s)); }
