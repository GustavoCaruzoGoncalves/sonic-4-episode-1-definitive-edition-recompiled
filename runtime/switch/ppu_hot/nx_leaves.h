/* Short leaf functions of the game written for the host. direct.py puts the call at the top of
 * the generated function, whose body stays for every case these do not take. Each was compared
 * with the generated code bit by bit (docs/ARCHITECTURE_REDESIGN_PHASE_3). */
#pragma once
extern "C" uint32_t ppu_hle_inject_base;            /* set before guest code runs */
/* A load that can be libgcm's ref word: only that word needs the long way. */
static inline __attribute__((always_inline)) uint32_t nx_ref32_here(uint64_t a)
{
    return __builtin_expect((uint32_t)a != ppu_hle_inject_base + 0x2008u, 1) ? nx_dld32(a) : (uint32_t)ppu_fx_ld32(a);
}
/* fn_00216F74, memcpy: 1 if the copy is done. One test for each line stored to instead of one for
 * each word. Left to the game's code: overlap (its direction is part of what it does), lines that
 * need the long way, and lengths no copy of a frame has. */
static inline int nx_copy(uint64_t to, uint64_t from, uint64_t n)
{
    const uint32_t d = (uint32_t)to, s = (uint32_t)from;
    if (n - 1u >= 0x10000u || (uint64_t)d + n > 0x100000000ull || (uint64_t)s + n > 0x100000000ull || d - s < n || s - d < n) return 0;
    for (uint32_t line = d >> 7; line <= (d + (uint32_t)n - 1u) >> 7; line++)
        if (__builtin_expect((nx_coh_final[line >> 3] >> (line & 7u)) & 1u, 0)) return 0;
    /* The generated stores are volatile: nothing may move across them. The same holds here. */
    __asm__ volatile("" : : : "memory");
    std::memcpy(nx_vb_final + d, nx_vb_final + s, n);
    __asm__ volatile("" : : : "memory");
    return 1;
}
/* fn_00169148: 46 fields of a material become a key of 80 bits. Nearly every material asked for is
 * equal to the thread's previous one, contents included; the pointer alone would not tell. */
static inline void nx_material_key(ppu_context* ctx, uint64_t out, uint64_t in)
{
    static const uint8_t width[46] = { 1,1,1,1,1,2,1,1,1,2,2,2,1,2,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,2,1,1,1,1,1,1,3,3,3,3,3,3,3,3,6,8 };
    static struct alignas(64) { uint8_t from[184]; uint64_t hi, lo; bool have; } last[64];
    const uint8_t* const p = nx_vb_final + (uint32_t)in;
    auto& k = last[(ctx->thread_id - 1u) & 63u];
    if (!(k.have && ctx->thread_id - 1u < 64u && !std::memcmp(k.from, p, sizeof k.from))) {
        std::memcpy(k.from, p, sizeof k.from);
        uint64_t lo = 0, hi = 0;
        for (int i = 45; i >= 0; i--) {
            const int w = width[i];
            uint32_t v; std::memcpy(&v, k.from + 4 * i, 4); v = __builtin_bswap32(v) - (i >= 36 && i < 44 ? 0xFFFFFFFDu : 0u);
            hi = hi << w | lo >> (64 - w); lo = lo << w | (uint64_t)(int64_t)(int32_t)v;
        }
        k.hi = hi; k.lo = lo; k.have = true;
    }
    const uint64_t hi = k.hi, lo = k.lo;
    nx_ost64((uint32_t)out + 8ull, lo); nx_ost64((uint32_t)out, hi);
}
/* fn_0016DFA0: a bound for the scale of a matrix, from the lengths of its columns and their products. */
#if defined(__aarch64__)
typedef float32x4_t nx_v4;
static inline nx_v4 nx_row(const uint8_t* p){ return vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(p))); }
static inline double nx_matrix_scale(const uint8_t* m){
  const nx_v4 a=nx_row(m),b=nx_row(m+16),c=nx_row(m+32);
  const nx_v4 t0=vzip1q_f32(a,c),t1=vzip2q_f32(a,c),b1=b;               /* a0 c0 a1 c1 / a2 c2 .. */
  const nx_v4 X=vzip1q_f32(t0,vdupq_laneq_f32(b1,0)),Y=vcombine_f32(vzip1_f32(vget_high_f32(t0),vdup_laneq_f32(b1,1)),vdup_lane_f32(vget_high_f32(t0),1)),Z=vzip1q_f32(t1,vdupq_laneq_f32(b1,2)); /* a b c * */
  const nx_v4 S=vaddq_f32(vaddq_f32(vmulq_f32(X,X),vmulq_f32(Y,Y)),vmulq_f32(Z,Z));
  const uint8x16_t rot={4,5,6,7,8,9,10,11,0,1,2,3,12,13,14,15};
#define NX_R(v) vreinterpretq_f32_u8(vqtbl1q_u8(vreinterpretq_u8_f32(v),rot))
  const nx_v4 D=vabsq_f32(vaddq_f32(vaddq_f32(vmulq_f32(X,NX_R(X)),vmulq_f32(Y,NX_R(Y))),vmulq_f32(Z,NX_R(Z)))); /* ab bc ca */
#undef NX_R
  float s[4],d[4]; vst1q_f32(s,S); vst1q_f32(d,D);
#else
typedef __m128 nx_v4;
static inline nx_v4 nx_row(const uint8_t* p){ const __m128i k=_mm_setr_epi8(3,2,1,0,7,6,5,4,11,10,9,8,15,14,13,12); return _mm_castsi128_ps(_mm_shuffle_epi8(_mm_loadu_si128((const __m128i*)p),k)); }
static inline double nx_matrix_scale(const uint8_t* m){
  nx_v4 X=nx_row(m),Y=nx_row(m+16),Z=nx_row(m+32),W=_mm_setzero_ps(); _MM_TRANSPOSE4_PS(X,Y,Z,W);      /* X=ax bx cx 0 */
  const nx_v4 S=_mm_add_ps(_mm_add_ps(_mm_mul_ps(X,X),_mm_mul_ps(Y,Y)),_mm_mul_ps(Z,Z));
#define NX_R(v) _mm_shuffle_ps(v,v,_MM_SHUFFLE(3,0,2,1))
  const nx_v4 D=_mm_andnot_ps(_mm_set1_ps(-0.0f),_mm_add_ps(_mm_add_ps(_mm_mul_ps(X,NX_R(X)),_mm_mul_ps(Y,NX_R(Y))),_mm_mul_ps(Z,NX_R(Z)))); /* ab bc ca */
#undef NX_R
  float s[4],d[4]; _mm_storeu_ps(s,S); _mm_storeu_ps(d,D);
#endif
  float l=s[0]>s[1]?s[0]:s[1]; l=l>s[2]?l:s[2];
  float o=d[0]>d[2]?d[0]:d[2]; o=o>d[1]?o:d[1];                    /* |ab|,|ac|,|bc| in the game's order */
  const float r=l+(o+o);
  if(__builtin_expect(r!=r,0)){ const uint64_t q=0x7FF8000000000000ull; double x; memcpy(&x,&q,8); return x; }
  return sqrt((double)r);
}
