/* The few NEON operations of nx_hash.h and nx_program_memo.h on an x86 PC, for the tests only. */
#pragma once
#include <immintrin.h>
#include <stdint.h>
typedef __m128i uint8x16_t; typedef __m128i uint64x2_t; typedef uint64_t uint64x1_t;
#define vld1q_u8(p) _mm_loadu_si128((const __m128i*)(p))
#define veorq_u8 _mm_xor_si128
#define vorrq_u8 _mm_or_si128
#define vandq_u8 _mm_and_si128
#define vdupq_n_u8(v) _mm_set1_epi8((char)(v))
#define vreinterpretq_u64_u8(v) (v)
#define vreinterpretq_u8_u64(v) (v)
#define vcreate_u64(v) (v)
#define vcombine_u64(lo, hi) _mm_set_epi64x((long long)(hi), (long long)(lo))
#define vgetq_lane_u64(v, n) ((uint64_t)_mm_extract_epi64((v), (n)))
#define vaeseq_u8(s, k) _mm_aesenclast_si128(_mm_xor_si128((s), (k)), _mm_setzero_si128())
#define vaesmcq_u8(x) _mm_aesenc_si128(_mm_aesdeclast_si128((x), _mm_setzero_si128()), _mm_setzero_si128())
typedef __m128i uint32x4_t;
#define vreinterpretq_u32_u8(v) (v)
#define vrev32q_u8(v) _mm_shuffle_epi8((v), _mm_set_epi8(12, 13, 14, 15, 8, 9, 10, 11, 4, 5, 6, 7, 0, 1, 2, 3))
#define vld1q_u32(p) _mm_loadu_si128((const __m128i*)(p))
#define vst1q_u32(p, v) _mm_storeu_si128((__m128i*)(p), (v))
#define vaddq_u32 _mm_add_epi32
#define vdupq_n_u32(v) _mm_set1_epi32((int)(v))
