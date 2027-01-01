// Producer of the native command list. It keeps no copy of the RSX state: the consumer compares with the real one.
#include "nr_list.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
// Addresses of the European edition, written in full so that tools/regions can change them.
#define A_CONTEXT 0x00460418u     // pointer to the libgcm context
#define A_SAMPLERS 0x0032ADA4u    // pointers that the functions take from the table of r2
#define A_ARRAYS 0x0032ABD8u
#define A_VERTEX 0x0032ABC8u
#define A_MATERIAL_FLAGS 0x0032A93Cu
#define A_MATERIAL 0x0032A8F0u
#define A_OBJECT 0x0032A8ECu
#define A_OBJECT_FLAGS 0x0032A86Cu
#define DATA_LO 0x32D000u         // the game's own variables, for the check of side effects
#define DATA_N 0x134000u
extern unsigned cellGcm_flip_request_count(void);
extern uint32_t nr_put(void), nr_io_to_ea(uint32_t);
static uint32_t be(uint32_t a) { uint32_t v; memcpy(&v, vm_base + a, 4); return __builtin_bswap32(v); }
static void wr(uint32_t a, uint32_t v) { v = __builtin_bswap32(v); memcpy(vm_base + a, &v, 4); }
uint32_t nr_data[NR_WORDS]; int nr_on; nr_regs nr_lists[NR_LISTS]; static uint32_t lists; uint32_t nr_play_w; nr_list_stats nr_ls;
int nr_list_learning, nr_has_98; uint32_t nr_arg_98;
static uint32_t w, mark_at, mark_put, mark_begin;
static struct { uint32_t a, v; } fx_[64]; static int n_fx;
static void put(uint32_t v) { nr_data[w++ & (NR_WORDS - 1)] = v; }
static void reg(uint32_t m, uint32_t v) { put(NR_T_REG | m); put(v); }
static void fx(uint32_t a, uint32_t v) { if (nr_on == 8) { for (int i = 0; i < n_fx; i++) if (fx_[i].a == a) { fx_[i].v = v; return; } if (n_fx < 64) { fx_[n_fx].a = a; fx_[n_fx++].v = v; } } else wr(a, v); }
static void copy(uint32_t a, uint32_t n)
{
    const uint32_t i = w & (NR_WORDS - 1);
    if (i + n <= NR_WORDS) memcpy(nr_data + i, vm_base + a, 4 * n); else for (uint32_t k = 0; k < n; k++) memcpy(&nr_data[(w + k) & (NR_WORDS - 1)], vm_base + a + 4 * k, 4);
    w += n;
}

uint64_t nr_cpu_ns(void)
{
#ifdef _WIN32
    return 0;
#else
    struct timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return (uint64_t)t.tv_sec * 1000000000ull + t.tv_nsec;
#endif
}

int nr_list_active(void)
{
    static int native; static uint32_t frame = ~0u; static _Thread_local char here; static char* me;
    const uint32_t f = cellGcm_flip_request_count();
    if (!me) me = &here; else if (me != &here) { nr_ls.foreign++; return 0; }
    if (f != frame) {                                    // a frame is one way or the other from its first hooked call
        static int A = -1, B, swap; if (A < 0) { const char* e = getenv("NR_B"); B = e ? atoi(e) : 1 << 30; e = getenv("NR_SWAP"); swap = e && *e == '1'; e = getenv("NR_A"); A = e ? atoi(e) : 0; }
        static uint64_t was; const uint64_t c = nr_on == 7 ? 0 : nr_cpu_ns();
        if (frame != ~0u && f == frame + 1 && (int)frame >= A && (int)frame < B) { nr_ls.cpu[native] += c - was; nr_ls.frames[native]++; }
        was = c; frame = f; native = nr_on < 9 || nr_on == 11 || ((f >> 3 ^ swap) & 1);
    }
    return native && nr_on != 10;                        // 10: control, both groups untouched
}

// Ready lists of registers, by what they were made from. Entries are never rewritten: the consumer may still be reading them.
typedef struct { uint8_t key[56]; uint32_t which, list, arg98; int has98, bad; } slot;
static slot T[4096]; static slot* learn; static uint32_t learn_from, learn_begin;
static slot* find(const uint8_t k[56], uint32_t which)
{
    uint64_t h = which; for (int i = 0; i < 56; i += 8) { uint64_t v; memcpy(&v, k + i, 8); h = (h ^ v) * 0x9E3779B97F4A7C15ull; h ^= h >> 29; }
    for (uint32_t i = 0; i < 64; i++) { slot* s = &T[(h + i) & 4095]; if (!s->which) { s->which = which; memcpy(s->key, k, 56); s->list = ~0u; return s; } if (s->which == which && !memcmp(s->key, k, 56)) return s; }
    return NULL;
}
static int plain(uint32_t m) { return m >= 0x180 && m < 0x2000 && m != 0x1808 && m != 0x1814 && m != 0x1824 && m != 0x1818 && !(m >= 0xB80 && m < 0xC00) && !(m >= 0x1E9C && m < 0x1EA0) && !(m >= 0x1EFC && m < 0x1F80) && !(m >= 0x1D6C && m < 0x1D78) && m != 0x1D94 && m != 0x1800 && m != 0x17C8; }
static uint32_t parse(uint32_t a, uint32_t z)            // queue words to a list; ~0 when they are more than plain registers
{
    if (lists == NR_LISTS || z < a) return ~0u;
    nr_regs* l = &nr_lists[lists]; l->n = 0;
    while (a < z) {
        const uint32_t h = be(a), n = h >> 18 & 0x7FF, m = h & 0x1FFC; a += 4; if (!h) continue;
        if (h & 0xE000E003u) return ~0u;
        for (uint32_t i = 0; i < n; i++, a += 4) { if (m + 4 * i == 0x1714) continue; if (l->n == 64 || !plain(m + 4 * i)) return ~0u; l->rv[2 * l->n] = m + 4 * i; l->rv[2 * l->n++ + 1] = be(a); }
    }
    return lists++;
}
void nr_list_learned(void)
{
    const uint32_t c = be(A_CONTEXT); slot* s = learn; learn = NULL; nr_list_learning = 0; if (!s) return;
    if (be(c) != learn_begin) return;                    // the queue changed segment in the middle: next time
    s->list = parse(learn_from, be(c + 8)); s->bad = s->list == ~0u; s->has98 = nr_has_98; s->arg98 = nr_arg_98;
}
static int state(uint32_t which, const uint8_t k[56])
{
    slot* s = find(k, which); if (!s || s->bad) return 0;
    if (s->list == ~0u) { const uint32_t c = be(A_CONTEXT); learn = s; learn_from = be(c + 8); learn_begin = be(c); nr_list_learning = 1; nr_has_98 = 0; return 0; }
    put(NR_T_LIST | s->list); nr_has_98 = s->has98; nr_arg_98 = s->arg98; return 1;
}

int nr_list_take(int what, uint32_t r3, uint32_t r4, uint32_t r5, uint32_t r6, uint32_t r7)
{
    nr_ls.calls++; n_fx = 0; nr_has_98 = 0;
    if (w - __atomic_load_n(&nr_play_w, __ATOMIC_ACQUIRE) > NR_WORDS / 2) { nr_ls.kept_original++; return 0; }
    const uint32_t from = w; int ok = 1;
    switch (what) {
    case NL_MATRIX: put(NR_T_VC | 4u << 12 | r4); copy(r5, 16); break;
    case NL_VECTORS1: r6 = 1; r7 = 0;                    // falls through
    case NL_VECTORS: if (r6 && r4 + r7 + r6 <= 512) { put(NR_T_VC | r6 << 12 | (r4 + r7)); copy(r5, 4 * r6); } else ok = !r6; break;
    case NL_VP: put(NR_T_VP); put(be(r3 + 4)); put(be(r3 + 8)); break;
    case NL_FP: { uint8_t k[56] = {0}; const uint32_t at = be(r3 + 4), n = be(r3 + 8); uint64_t h = 1469598103934665603ull; if (n > 1024) { ok = 0; break; }
        for (uint32_t i = 0; i < n; i += 4) { uint32_t v; memcpy(&v, vm_base + at + i, 4); h = (h ^ v) * 0x9E3779B97F4A7C15ull; h ^= h >> 31; }
        memcpy(k, &at, 4); memcpy(k + 4, &n, 4); memcpy(k + 8, &h, 8); slot* s = find(k, 3);
        if (!s || s->bad) { ok = 0; break; } if (s->list == ~0u) { s->list = parse(at, at + n); s->bad = s->list == ~0u; if (s->bad) { ok = 0; break; } }
        put(NR_T_LIST | s->list); break; }
    case NL_FPADDR: reg(0x08E4, (r5 + 1) | r4); break;
    case NL_PIXEL: {
        const uint32_t e = be(r4), loc = vm_base[r3 + 0x2C]; if (e == 0xFFFFFFFFu) break;
        const uint32_t i = vm_base[e] == 1 ? vm_base[e + 1] : (uint32_t)vm_base[e + 2] << 8 | vm_base[e + 3]; if (!i) break;
        const uint32_t t = e + 4 * i, n = be(t); if (!n) break; if (n > 4096) { ok = 0; break; }
        put(NR_T_PIX | n); put(loc); for (int k = 0; k < 4; k++) put(be(r5 + 4 * k)); for (uint32_t k = 1; k <= n; k++) put(be(t + 4 * k));
        if (!(be(r3 + 0x30) & 1)) reg(0x08E4, (loc + 1) | be(r3 + 0x20));
        fx(r3 + 0x30, be(r3 + 0x30) | 2); break; }
    case NL_TEXTURE: {
        const uint32_t r = 0x1A00 + 32 * (r4 & 0xFF), st = be(A_SAMPLERS) + r4 * 20, v = be(st + 8);
        if (!(v >> 31)) { fx(st + 8, v | 0x80000000u); reg(r + 0x0C, v | 0x80000000u); }
        reg(r, be(r3 + 0x2C)); reg(r + 4, be(r3 + 0x30) + 1); reg(r + 0x18, be(r3 + 0x38)); reg(0x1840 + 4 * (r4 & 0xFF), be(r3 + 0x3C)); reg(r + 0x10, be(r3 + 0x34)); break; }
    case NL_SAMPLER: {
        const uint32_t r = 0x1A00 + 32 * r4, st = be(A_SAMPLERS) + r4 * 20, to[5] = {r + 0x14, r + 8, r + 0x0C, 0x0B00 + 4 * r4, r + 0x1C}; static const uint8_t from_[5] = {0x40, 0x44, 0x48, 0x4C, 0x50};
        for (int i = 0; i < 5; i++) { const uint32_t v = be(r3 + from_[i]); if (be(st + 4 * i) != v) { fx(st + 4 * i, v); reg(to[i], v); } } break; }
    case NL_ARRAYS: {
        const uint32_t o = be(A_ARRAYS) + 4, v = be(o), p = be(A_VERTEX); if (v == r4) break;
        fx(o, r4); if ((v & 0xFFFFFF) != r4) { reg(0x1738, 0); reg(0x173C, r4); }
        if (v >> 24) for (uint32_t i = 0, n = be(p + 0x340); i < n; i++) { const uint32_t e = p + 0x280 + 12 * i, a = 4u * vm_base[e + 3]; if (a >= 64) { ok = 0; break; } reg(0x1740 + a, be(e + 4)); reg(0x1680 + a, be(e + 8)); } break; }
    case NL_STATE: { uint8_t k[56] = {0}; memcpy(k, vm_base + r3 + 0x38, 8); memcpy(k + 8, vm_base + r4, 40); memcpy(k + 48, vm_base + be(A_MATERIAL_FLAGS), 4); ok = state(1, k); if (ok) fx(be(A_MATERIAL) + 4, r4); break; }
    case NL_OBJECT: { uint8_t k[56] = {0}; memcpy(k, vm_base + r3 + 0x38, 8); memcpy(k + 8, &r4, 4); memcpy(k + 12, vm_base + be(A_OBJECT_FLAGS), 4); ok = state(2, k); if (ok) fx(be(A_OBJECT), r4); break; }
    case NL_DRAW: {
        const uint32_t at = r5 * 2 + be(be(A_ARRAYS)); reg(0x181C, at); reg(0x1820, be(be(A_VERTEX) + 0x358) | 0x10);
        put(NR_T_DRAW | r4); put(0); put(r6); put((((at + 0x7F) & ~0x7Fu) - at) >> 1); break; }
    }
    if (!ok) { w = from; n_fx = 0; nr_ls.kept_original++; return 0; }
    nr_ls.words += w - from; return 1;
}

int nr_list_room(void) { const uint32_t c = be(A_CONTEXT); return be(c + 8) + 8 <= be(c + 4); }
void nr_list_mark(uint32_t method)
{
    const uint32_t c = be(A_CONTEXT), at = be(c + 8), p = nr_put(); nr_ls.markers++;
    __atomic_thread_fence(__ATOMIC_RELEASE);
    // Nobody wrote since our last marker and it was not handed over yet: it can say more.
    if (method == NR_M_PLAY && nr_on != 8 && mark_at && at == mark_at + 8 && p == mark_put && be(c) == mark_begin) { wr(mark_at + 4, w & 0xFFFFFF); nr_ls.joined++; return; }
    wr(at, 1u << 18 | method); wr(at + 4, w & 0xFFFFFF); wr(c + 8, at + 8);
    mark_at = method == NR_M_PLAY ? at : 0; mark_put = p; mark_begin = be(c);
}

// Check mode: what the original left in the game's memory against what the native version would have written.
// Other threads of the game change its memory too, so windows of the same length with no covered call in them show whose addresses are whose.
static uint8_t *before, others[DATA_N / 4]; static uint16_t ours[DATA_N / 4]; static uint32_t turn; static int deep;
static void snap(void) { if (!before) before = malloc(DATA_N); memcpy(before, vm_base + DATA_LO, DATA_N); }
static void look(int control)
{
    const uint32_t c = be(A_CONTEXT);
    for (uint32_t b = 0; b < DATA_N; b += 4096) if (memcmp(before + b, vm_base + DATA_LO + b, 4096)) for (uint32_t a = b; a < b + 4096; a += 4) if (memcmp(before + a, vm_base + DATA_LO + a, 4)) {
        const uint32_t at = DATA_LO + a; int known = at >= c && at < c + 16; for (int i = 0; i < n_fx; i++) known |= fx_[i].a == at;
        if (control) others[a / 4] = 1; else if (!known && ours[a / 4] < 65535) ours[a / 4]++;
    }
}
void nr_list_check_begin(void) { deep = ++turn % 499 == 0; if (deep) { for (int i = 0; i < 4; i++) { snap(); look(1); } snap(); } }
void nr_list_check_end(void)
{
    for (int i = 0; i < n_fx; i++) { nr_ls.fx++; if (be(fx_[i].a) != fx_[i].v) { if (nr_ls.fx_bad++ < 20) fprintf(stderr, "[nl] memory %08X is %08X, native %08X\n", fx_[i].a, be(fx_[i].a), fx_[i].v); } }
    if (deep) look(0);
}
void nr_list_stray(FILE* f)
{
    uint32_t both = 0, only = 0; for (uint32_t a = 0; a < DATA_N / 4; a++) if (ours[a]) { if (others[a]) both++; else { only++; if (only <= 40) fprintf(f, "only_in_covered_windows %08X %u\n", DATA_LO + 4 * a, ours[a]); } }
    fprintf(f, "addresses changed in covered windows: %u also changed without them, %u not; windows %u\n", both, only, turn / 499);
}

void nr_start(void)
{
    const char* e = getenv("SONIC4_NATIVE_DRAW"); const int v = e && *e ? atoi(e) : 1;
    nr_on = v == 1 ? 7 : v >= 7 && v <= 11 ? v : 0;
    fprintf(stderr, "[native draw] %s\n", !nr_on ? "off" : nr_on == 7 ? "on" : "test");
}
