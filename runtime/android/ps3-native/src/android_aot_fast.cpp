/* The shared copies of the primitives in android_aot_fast.h. */
/* Before the header, which would make their symbols hidden. */
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include "android_aot_fast.h"
#undef vm_read8
#undef vm_read16
#undef vm_read32
#undef vm_read64
#undef vm_write8
#undef vm_write16
#undef vm_write32
#undef vm_write64
#undef ppu_mm
#undef ppu_mm_take
#undef ppu_aot_frame

/* ppu_mm_take()'s snapshot of globals that are final before guest code runs.
 * Zero spans until the first access fills it in, on its way through the cold
 * half. While g_null_sweep_hi or g_barrier_sync_watch is set every store must take
 * the full path: whoever changes one calls ppu_fx_store_watch(), which makes st_span
 * 0 meanwhile, so a store has no separate test for them. One cache line. */
static struct alignas(64) {
    uint8_t* vb;
    int64_t ld_span, st_span;
    const unsigned char* bits;
    uint32_t poll, put;
} g_fx __attribute__((visibility("hidden")));

static std::mutex g_fx_lock;                    /* fill and watch changes only */
static int64_t g_fx_st_span;                    /* st_span with no watch set */
extern "C" __attribute__((visibility("hidden"))) void ppu_fx_store_watch(void)
{
    std::lock_guard<std::mutex> hold(g_fx_lock);
    __atomic_store_n(&g_fx.st_span, (g_null_sweep_hi | g_barrier_sync_watch) ? 0 : g_fx_st_span, __ATOMIC_RELEASE);
}
static void fx_fill(void)
{
    if (__atomic_load_n(&g_fx.vb, __ATOMIC_ACQUIRE) || !vm_base || !g_spu_coh_bits) return;
    std::lock_guard<std::mutex> hold(g_fx_lock);
    if (g_fx.vb) return;
    const ppu_mm m = ppu_mm_take();
    g_fx.poll = m.poll; g_fx.put = m.put; g_fx.bits = g_spu_coh_bits;
    __atomic_store_n(&g_fx.vb, m.vb, __ATOMIC_RELEASE);
    __atomic_store_n(&g_fx.ld_span, m.ld_span, __ATOMIC_RELEASE);
    g_fx_st_span = m.st_span;
    __atomic_store_n(&g_fx.st_span, (g_null_sweep_hi | g_barrier_sync_watch) ? 0 : m.st_span, __ATOMIC_RELEASE);
}

/* A guest access is one host access at any alignment, which AArch64 makes
 * single-copy atomic when it is aligned, as on Cell. */
template <class T> struct raw { typedef volatile T __attribute__((aligned(1))) type; };
static inline uint8_t  swap(uint8_t v)  { return v; }
static inline uint16_t swap(uint16_t v) { return __builtin_bswap16(v); }
static inline uint32_t swap(uint32_t v) { return __builtin_bswap32(v); }
static inline uint64_t swap(uint64_t v) { return __builtin_bswap64(v); }

/* One address computation per access: the compiler otherwise repeats it per field. */
static inline __attribute__((always_inline)) decltype(&g_fx) fx(void)
{
    auto* f = &g_fx;
    __asm__("" : "+r"(f));
    return f;
}

extern "C" {
static PPU_FX_COLD void ppu_fx_checkpoint(uint64_t id) { ppu_scheduler_checkpoint(id); }
PPU_FX_HOT void ppu_fx_schedule(uint64_t id)
{
    if (__builtin_expect(id - 1u < 64u && !__atomic_load_n(&ppu_scheduler_preempt[id - 1u][0], __ATOMIC_RELAXED), 1)) return;
    ppu_fx_checkpoint(id);
}
#define PPU_FX_ACCESS(W, T) \
static PPU_FX_COLD T ppu_fx_read##W(uint64_t a) { fx_fill(); return vm_read##W(a); } \
static PPU_FX_COLD void ppu_fx_write##W(uint64_t a, T v) { fx_fill(); vm_write##W(a, v); } \
PPU_FX_HOT T ppu_fx_ld##W(uint64_t a) \
{ \
    const uint32_t ea = (uint32_t)a; \
    const auto* f = fx(); \
    if (__builtin_expect(vm_mm_in(f->ld_span, ea, sizeof(T)) && (W != 32 || ea != f->poll), 1)) \
        return swap((T)*(raw<T>::type*)(f->vb + ea)); \
    return ppu_fx_read##W(a); \
} \
PPU_FX_HOT void ppu_fx_st##W(uint64_t a, T v) \
{ \
    const uint32_t ea = (uint32_t)a; \
    const auto* f = fx(); \
    if (__builtin_expect(vm_mm_in(f->st_span, ea, sizeof(T)) && (W != 32 || ea != f->put) && \
                         !((f->bits[ea >> 10] >> ((ea >> 7) & 7u)) & 1u), 1)) { \
        *(raw<T>::type*)(f->vb + ea) = swap(v); \
        return; \
    } \
    ppu_fx_write##W(a, v); \
}
PPU_FX_ACCESS(8, uint8_t)
PPU_FX_ACCESS(16, uint16_t)
PPU_FX_ACCESS(32, uint32_t)
PPU_FX_ACCESS(64, uint64_t)
/* The poll and put words are special to 32-bit accesses only; a run that covers one
 * goes the long way whatever its accesses are. */
PPU_FX_HOT uint8_t* ppu_fx_rd(uint64_t a, uint32_t n)
{
    const uint32_t ea = (uint32_t)a;
    const auto* f = fx();
    if (__builtin_expect(vm_mm_in(f->ld_span, ea, n) && f->poll - ea >= n, 1)) return f->vb + ea;
    return nullptr;
}
PPU_FX_HOT uint8_t* ppu_fx_wr(uint64_t a, uint32_t n)
{
    const uint32_t ea = (uint32_t)a;
    const auto* f = fx();
    if (__builtin_expect(!vm_mm_in(f->st_span, ea, n) || f->poll - ea < n || f->put - ea < n, 0)) return nullptr;
    const uint32_t last = (ea + n - 1u) >> 7;
    for (uint32_t line = ea >> 7; line <= last; line++)
        if (__builtin_expect((f->bits[line >> 3] >> (line & 7u)) & 1u, 0)) return nullptr;
    return f->vb + ea;
}
}

static inline ppu_aot_frame** frame_slot(uint64_t tid)
{
    return __builtin_expect(tid - 1u < 63u, 1) ? &ppu_aot_frames[tid] : ppu_aot_frame_slot(tid);
}
extern "C" PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*);
/* Address of g_trampoline_fn on the host thread that runs each guest thread. Finding
 * a thread-local goes through the dynamic linker's resolver, on every return of a
 * lifted call. The outermost frame sets it: a guest thread's frames all belong to one
 * host thread, or the frame chain itself would already be wrong. */
static void (**g_fx_trampoline[64])(void*);
static __attribute__((noinline, cold)) void outermost(uint64_t thread)
{
    /* The execution depth is only ever tested for zero: count the outermost frame. */
    guest_process_execution_enter();
    if (thread - 1u < 63u) g_fx_trampoline[thread] = &g_trampoline_fn;
}
ppu_aot_fast_frame::ppu_aot_fast_frame(ppu_context* ctx, const uint32_t* points, uint64_t* saved, unsigned n) noexcept
    : context(ctx), thread(ctx->thread_id), pcs(points), stacks(saved), count(n), noted(0)
{
    ppu_aot_frame** s = frame_slot(thread);
    previous = *s;
    if (__builtin_expect(!previous, 0)) outermost(thread);
    *s = base();
}
ppu_aot_fast_frame::~ppu_aot_fast_frame()
{
    ppu_aot_frame** s = frame_slot(thread);
    if (__builtin_expect(*s != base(), 0)) ppu_aot_frame_lifetime_error();
    *s = previous;
    if (__builtin_expect(!previous, 0)) guest_process_execution_leave();
}
void ppu_aot_fast_frame::enter(unsigned slot) noexcept
{
    stacks[slot] = context->gpr[1];
    noted |= uint64_t(1) << (slot & 63u);           /* unused for more than 64 */
    if (__builtin_expect(__atomic_load_n(&ppu_aot_trace_state, __ATOMIC_RELAXED) != 0, 0)) base()->note(slot);
    context->lr = pcs[slot];
}
/* The lifter's DRAIN_TRAMPOLINE. */
static __attribute__((noinline, cold)) void drain(ppu_context* ctx)
{
    while (g_trampoline_fn) {
        void (*fn)(void*) = g_trampoline_fn;
        g_trampoline_fn = nullptr;
        fn(ctx);
    }
}
static __attribute__((noinline, cold)) void leave_slow(ppu_aot_fast_frame* f, unsigned slot)
{
    if (g_trampoline_fn) drain(f->context);
    if (__atomic_load_n(&ppu_aot_trace_state, __ATOMIC_RELAXED) == 0 &&
        f->context->thread_id == f->thread && f->context->lr == f->pcs[slot] &&
        f->context->gpr[1] == f->stacks[slot]) return;
    f->base()->after(slot);
}
void ppu_aot_fast_frame::leave(unsigned slot)
{
    if (__builtin_expect(__atomic_load_n(&ppu_aot_trace_state, __ATOMIC_RELAXED) == 0 &&
                         thread - 1u < 63u && !*g_fx_trampoline[thread] &&
                         context->thread_id == thread && context->lr == pcs[slot] &&
                         context->gpr[1] == stacks[slot], 1)) return;
    leave_slow(this, slot);
}
extern "C" void ppu_fx_tail(void (*fn)(void*)) { g_trampoline_fn = fn; }

#ifdef PPU_CR_VERIFY
/* The register the generated code would have kept in ctx->cr, per context. */
extern "C" uint32_t* ppu_fx_cr_shadow(const void* ctx) {
    static struct { std::atomic<const void*> ctx; uint32_t cr; } table[256];
    for (auto& entry : table) {
        const void* owner = entry.ctx.load(std::memory_order_acquire);
        if (owner == ctx) return &entry.cr;
        if (!owner && (entry.ctx.compare_exchange_strong(owner, ctx) || owner == ctx)) return &entry.cr;
    }
    fprintf(stderr, "[AOT-CR] too many contexts\n");
    abort();
}
extern "C" uint32_t ppu_fx_cr_check(uint32_t local, uint32_t original, const char* function, int line) {
    static std::atomic<unsigned long> tests{0}, wrong{0};
    const unsigned long n = tests.fetch_add(1, std::memory_order_relaxed) + 1;
    if (__builtin_expect(local != original, 0) && wrong.fetch_add(1) < 200)
        fprintf(stderr, "[AOT-CR] MISMATCH %s:%d local=%x original=%x\n", function, line, local, original);
    if (n % 50000000 == 0) fprintf(stderr, "[AOT-CR] %lu tests, %lu mismatches\n", n, wrong.load());
    return original;
}
#endif

#ifdef PS3_NATIVE_PGO_GENERATE
/* The game process does not leave through exit(): write the counters while it runs. */
#include <pthread.h>
#include <unistd.h>
extern "C" int __llvm_profile_write_file(void);
extern "C" void __llvm_profile_set_filename(const char*);
static void* pgo_writer(void*)
{
    for (;;) {
        sleep(5);
        const char* path = getenv("PS3RECOMP_PGO_FILE");   /* from bench.env */
        if (!path) continue;
        __llvm_profile_set_filename(path);
        fprintf(stderr, "[pgo] profile written: %d\n", __llvm_profile_write_file());
    }
}
__attribute__((constructor)) static void pgo_start()
{
    pthread_t thread;
    pthread_create(&thread, nullptr, pgo_writer, nullptr);
}
#endif
