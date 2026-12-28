/* Thread placement, and how much processor time each thread takes. */
#include "nx_platform.h"
#include <switch.h>
#include <pthread.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_THREADS 96
static struct { Handle handle; char name[24]; u64 ticks, waited; bool live; } s_threads[MAX_THREADS];
static __thread int s_own = -1;
static unsigned s_count;
static Mutex    s_lock;
static u64      s_when, s_closed;

uint64_t nx_now_ns(void) { return armTicksToNs(armGetSystemTick()); }

static u64 ticks_of(Handle h)
{
    u64 value = 0;
    return R_SUCCEEDED(svcGetInfo(&value, InfoType_ThreadTickCount, h, TickCountInfo_Total)) ? value : 0;
}

static pthread_key_t  s_key;
static pthread_once_t s_once = PTHREAD_ONCE_INIT;
static void ended(void* slot)
{
    const unsigned i = (unsigned)(uintptr_t)slot - 1;
    mutexLock(&s_lock);
    s_closed += ticks_of(s_threads[i].handle);
    s_threads[i].live = false;
    mutexUnlock(&s_lock);
}
static void make_key(void) { pthread_key_create(&s_key, ended); }

void nx_thread_register(const char* name)
{
    pthread_once(&s_once, make_key);
    const Handle self = threadGetCurHandle();
    const uintptr_t known = (uintptr_t)pthread_getspecific(s_key);
    mutexLock(&s_lock);
    unsigned i = known ? (unsigned)known - 1 : 0;
    if (!known) while (i < s_count && s_threads[i].live) ++i;
    if (i < MAX_THREADS) {
        if (i == s_count) ++s_count;
        s_threads[i].handle = self;
        s_threads[i].live = true;
        if (!known) s_threads[i].ticks = 0;
        snprintf(s_threads[i].name, sizeof s_threads[i].name, "%s", name);
    }
    mutexUnlock(&s_lock);
    if (i < MAX_THREADS) s_own = (int)i;
    if (i < MAX_THREADS && !known) pthread_setspecific(s_key, (void*)(uintptr_t)(i + 1));

    /* Priority 0x3B is time-sliced by the kernel; more urgent ones run until they wait.
     * Audio blocks are short and have a deadline, so only those threads get that. */
    s32 priority = 0x3B;
    if (strcmp(name, "audio mix") == 0) priority = 0x2B;
    else if (!strncmp(name, "spu ", 4) || strstr(name, "_cellsurMix") || strstr(name, "_sys_mixer") || strstr(name, "Cri") || strstr(name, "CRI")) priority = 0x2C;
    /* The picture is shown by the video thread, so it goes before the game's own threads, after
     * sound. With that, every thread may use every core: late frames in a recorded act went
     * from about 150 to 40. Fixed cores were better while the video thread had no preference.
     * NX_CORES=AUDIO,DRAW,VIDEO,MAIN changes the masks; 0: the system's choice. */
    unsigned mask[4] = { 7, 7, 7, 7 };
    const char* cores = getenv("NX_CORES");
    if (cores) sscanf(cores, "%x,%x,%x,%x", &mask[0], &mask[1], &mask[2], &mask[3]);
    const unsigned m = priority < 0x30 ? mask[0] : strstr(name, "DRAW_THREAD") ? mask[1] : !strcmp(name, "video clock") || !strcmp(name, "video record") ? mask[2] : !strcmp(name, "ppu main") ? mask[3] : 0;
    if (m & 7) {
        const Result core = svcSetThreadCoreMask(self, 31 - __builtin_clz(m & 7), m & 7);
        fprintf(stderr, "[switch-thread] \"%s\" cores=%x rc=0x%X\n", name, m, core);
    }
    /* NX_PRIO=VIDEO,DRAW,MAIN tries other priorities (hexadecimal, 2C to 3B). */
    /* The drawing thread level with the video thread since the calls to Vulkan have a thread of
     * their own: with it one step below, 430 late frames at the first boss of the last stage; level, 17. */
    unsigned prio[3] = { 0x3A, 0x3A, 0x3B };
    const char* prios = getenv("NX_PRIO");
    if (prios) sscanf(prios, "%x,%x,%x", &prio[0], &prio[1], &prio[2]);
    const unsigned wanted = !strcmp(name, "video clock") || !strcmp(name, "video record") ? prio[0] : strstr(name, "DRAW_THREAD") ? prio[1] : !strcmp(name, "ppu main") ? prio[2] : 0;
    if (wanted >= 0x2C && wanted <= 0x3B) priority = (s32)wanted;
    const Result rc = svcSetThreadPriority(self, (u32)priority);
    fprintf(stderr, "[switch-thread] \"%s\" priority=0x%X rc=0x%X\n", name, priority, rc);
}

static void timeline_open(void);
uint64_t nx_threads_cpu_ns(void)
{
    static bool opened;
    if (!opened) { opened = true; timeline_open(); }
    mutexLock(&s_lock);
    u64 sum = s_closed;
    for (unsigned i = 0; i < s_count; ++i) if (s_threads[i].live) sum += ticks_of(s_threads[i].handle);
    mutexUnlock(&s_lock);
    return armTicksToNs(sum);
}

void nx_signals_report(void);
void nx_threads_report(unsigned frames)
{
    nx_signals_report();
    const u64 now = armGetSystemTick();
    const double wall = s_when ? (double)armTicksToNs(now - s_when) / 1e6 : 0;
    mutexLock(&s_lock);
    for (unsigned i = 0; i < s_count; ++i) {
        if (!s_threads[i].live) continue;
        const u64 t = ticks_of(s_threads[i].handle), used = t - s_threads[i].ticks;
        s_threads[i].ticks = t;
        const double ms = (double)armTicksToNs(used) / 1e6;
        if (wall > 0 && ms >= wall * 0.002)
            fprintf(stderr, "[switch-cpu] %-22s core%%=%5.1f ms_per_frame=%.3f\n", s_threads[i].name,
                    ms * 100.0 / wall, frames ? ms / frames : 0.0);
    }
    mutexUnlock(&s_lock);
    s_when = now;
}

/* Every guest thread asks for 256 MiB of stack and relies on it being backed on
 * demand. Here all of it would be taken from the heap at once. */
#define STACK_LIMIT (4u << 20)
#define STACK_FLOOR (512u << 10)
int __real_pthread_attr_setstacksize(pthread_attr_t*, size_t);
int __wrap_pthread_attr_setstacksize(pthread_attr_t* a, size_t size)
{
    if (size > STACK_LIMIT) size = STACK_LIMIT;
    if (size < STACK_FLOOR) size = STACK_FLOOR;
    return __real_pthread_attr_setstacksize(a, (size + 0xFFF) & ~(size_t)0xFFF);
}
/* libnx keeps the thread pointer in its own block and GCC reads it from there
 * (-mtp=soft). Clang, which compiles the lifted code, reads TPIDR_EL0: a register the
 * kernel saves for every thread and leaves to the program. */
void nx_thread_pointer(void) { __asm__ volatile("msr tpidr_el0, %0" :: "r"(__builtin_thread_pointer())); }
struct start { void* (*fn)(void*); void* arg; };
static void* begin(void* p)
{
    const struct start s = *(struct start*)p;
    free(p);
    nx_thread_pointer();
    return s.fn(s.arg);
}
int __real_pthread_create(pthread_t*, const pthread_attr_t*, void* (*)(void*), void*);
int __wrap_pthread_create(pthread_t* t, const pthread_attr_t* a, void* (*fn)(void*), void* arg)
{
    pthread_attr_t local;
    struct start* s = malloc(sizeof *s);
    if (!s) return ENOMEM;
    s->fn = fn; s->arg = arg;
    if (a) {
        const int rc = __real_pthread_create(t, a, begin, s);
        if (rc) free(s);
        return rc;
    }
    pthread_attr_init(&local);
    __real_pthread_attr_setstacksize(&local, STACK_FLOOR);
    const int rc = __real_pthread_create(t, &local, begin, s);
    if (rc) free(s);
    pthread_attr_destroy(&local);
    return rc;
}
/* Where every thread is, for a program that no longer does anything: return addresses as offsets
 * for addr2line, innermost first. */
static bool readable(u64 at)
{
    MemoryInfo info; u32 page;
    return at && !(at & 7) && R_SUCCEEDED(svcQueryMemory(&info, &page, at)) && (info.perm & Perm_R) && at + 16 <= info.addr + info.size;
}
void nx_threads_dump(void)
{
    extern const char _start[];
    const u64 base = (u64)(uintptr_t)_start;
    for (unsigned i = 0; i < s_count; ++i) {
        if (!s_threads[i].live || s_threads[i].handle == threadGetCurHandle()) continue;
        ThreadContext c;
        char line[400];
        if (R_FAILED(svcSetThreadActivity(s_threads[i].handle, ThreadActivity_Paused))) continue;
        const Result rc = svcGetThreadContext3(&c, s_threads[i].handle);
        int n = snprintf(line, sizeof line, "[stack] %-24s", s_threads[i].name);
        if (R_SUCCEEDED(rc)) {
            n += snprintf(line + n, sizeof line - n, " %llX %llX", (unsigned long long)(c.pc.x - base), (unsigned long long)(c.lr - base));
            u64 fp = c.fp;
            for (int k = 0; k < 14 && readable(fp); ++k) {
                const u64* f = (const u64*)fp;
                n += snprintf(line + n, sizeof line - n, " %llX", (unsigned long long)(f[1] - base));
                if (f[0] <= fp) break;
                fp = f[0];
            }
        }
        svcSetThreadActivity(s_threads[i].handle, ThreadActivity_Runnable);
        fprintf(stderr, "%s\n", line);
    }
}
/* Processor time of the live threads whose names contain these, in nanoseconds. */
void nx_threads_named(const char* const* names, uint64_t* out, uint64_t* waits, unsigned n)
{
    memset(out, 0, n * sizeof *out);
    memset(waits, 0, n * sizeof *waits);
    mutexLock(&s_lock);
    for (unsigned i = 0; i < s_count; ++i) {
        if (!s_threads[i].live) continue;
        for (unsigned k = 0; k < n; ++k) if (strstr(s_threads[i].name, names[k])) { out[k] += armTicksToNs(ticks_of(s_threads[i].handle)); waits[k] += armTicksToNs(s_threads[i].waited); break; }
    }
    mutexUnlock(&s_lock);
}
unsigned nx_threads_handle(unsigned i, char* name, size_t size)
{
    mutexLock(&s_lock);
    const unsigned h = i < s_count && s_threads[i].live ? s_threads[i].handle : 0;
    if (h && name) snprintf(name, size, "%s", s_threads[i].name);
    mutexUnlock(&s_lock);
    return h;
}

/* The system library enters the kernel on every signal, also when nobody waits, and the
 * runtime signals far more often than anyone waits. Waiters are counted here, by address: a
 * waiter counts itself while it still holds the mutex, so whoever changes the condition
 * under that mutex afterwards sees it. A shared slot only costs a call that was not needed. */
static unsigned s_waiters[256];
static unsigned long long s_signals, s_skipped;
static unsigned* waiters(const void* c) { const uintptr_t a = (uintptr_t)c; return &s_waiters[(a >> 3 ^ a >> 11) & 255]; }
static bool nobody(const void* c)
{
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    __atomic_add_fetch(&s_signals, 1, __ATOMIC_RELAXED);
    if (__atomic_load_n(waiters(c), __ATOMIC_SEQ_CST)) return false;
    __atomic_add_fetch(&s_skipped, 1, __ATOMIC_RELAXED);
    return true;
}
/* A thread above priority 0x3B keeps its core until it waits. One that instead asks again and
 * again -- a lock of the game's own, tried with a conditional store or a system call -- can keep
 * the thread it waits for from ever running. So: a thread that did many such things and has not
 * waited for 2 ms sleeps for a moment. Honest work rarely gets there, and then loses 0.1 ms. */
static __thread unsigned s_asked;
static __thread u64 s_ran_since;
static unsigned s_gave_way;
void nx_spin_note(void)
{
    if (++s_asked & 63) return;
    const u64 now = armGetSystemTick();
    if (!s_ran_since) { s_ran_since = now; return; }
    if (now - s_ran_since < 38400) return;                                  /* 19.2 MHz */
    __atomic_add_fetch(&s_gave_way, 1, __ATOMIC_RELAXED);
    svcSleepThread(100000);
    s_ran_since = armGetSystemTick();
}
/* Inside the runtime's own short locks: the holder is at most a few instructions from done,
 * unless it was interrupted. */
void nx_spin_pause(void)
{
    static __thread unsigned n;
    if (++n & 127) { __asm__ volatile("yield"); return; }
    svcSleepThread(10000);
}
/* Time a thread chose to wait. What is neither this nor processor time is time without a core. */
/* NX_TIMELINE=FIRST-LAST: between those steps of the game, every wait of 0.2 ms or more, with where
 * it was asked for, and every frame shown. Kept in memory, written at the end. */
typedef struct { u64 from, to; u32 step, where[5]; short thread; } moment;
enum { MOMENTS = 30000 };
static moment* s_moments;
static unsigned s_moments_count, s_moment_first, s_moment_last;
static void moment_add(u64 from, u64 to, int thread)
{
    extern unsigned cellGcm_flip_request_count(void);
    extern const char _start[];
    if (!s_moments) return;
    const unsigned step = cellGcm_flip_request_count();
    if (step < s_moment_first || step > s_moment_last) return;
    const unsigned at = __atomic_fetch_add(&s_moments_count, 1, __ATOMIC_RELAXED);
    if (at >= MOMENTS) return;
    moment* m = &s_moments[at];
    m->from = from; m->to = to; m->step = step; m->thread = (short)thread;
    memset(m->where, 0, sizeof m->where);
    if (thread < 0) return;
    const u64 low = (u64)(uintptr_t)__builtin_frame_address(0);
    const u64* f = (const u64*)low;
    for (int i = 0; i < 5; ++i) {
        const u64 next = f[0];
        m->where[i] = (u32)(f[1] - (u64)(uintptr_t)_start);
        if (next <= (u64)(uintptr_t)f || next - low > 0x40000 || next & 7) break;
        f = (const u64*)next;
    }
}
void nx_timeline_shown(void) { const u64 t = armGetSystemTick(); moment_add(t, t, -1); }
static void timeline_open(void)
{
    const char* e = getenv("NX_TIMELINE");
    if (e && sscanf(e, "%u-%u", &s_moment_first, &s_moment_last) == 2) s_moments = calloc(MOMENTS, sizeof *s_moments);
}
void nx_timeline_save(void)
{
    if (!s_moments) return;
    const unsigned n = s_moments_count < MOMENTS ? s_moments_count : MOMENTS;
    for (unsigned i = 0; i < n; ++i) {
        const moment* m = &s_moments[i];
        fprintf(stderr, "[timeline] %u %.3f %.3f %s| %x %x %x %x %x\n", m->step, (double)(m->from - s_moments[0].from) / 19200.0,
                (double)(m->to - m->from) / 19200.0, m->thread < 0 ? "SHOWN" : s_threads[m->thread].name, m->where[0], m->where[1], m->where[2], m->where[3], m->where[4]);
    }
}
static void waited(u64 from)
{
    if (s_own < 0) return;
    const u64 now = armGetSystemTick();
    s_threads[s_own].waited += now - from;
    if (s_moments && now - from >= 3840) moment_add(from, now, s_own);
}
int __real_nanosleep(const struct timespec*, struct timespec*);
int __wrap_nanosleep(const struct timespec* t, struct timespec* left)
{
    const u64 from = armGetSystemTick();
    const int rc = __real_nanosleep(t, left);
    waited(from);
    return rc;
}
int __real_clock_nanosleep(clockid_t, int, const struct timespec*, struct timespec*);
int __wrap_clock_nanosleep(clockid_t clock, int flags, const struct timespec* t, struct timespec* left)
{
    const u64 from = armGetSystemTick();
    const int rc = __real_clock_nanosleep(clock, flags, t, left);
    waited(from);
    return rc;
}
int __real_pthread_cond_signal(pthread_cond_t*);
int __real_pthread_cond_broadcast(pthread_cond_t*);
int __real_pthread_cond_wait(pthread_cond_t*, pthread_mutex_t*);
int __real_pthread_cond_timedwait(pthread_cond_t*, pthread_mutex_t*, const struct timespec*);
/* NX_WAKE_COST=1: processor time and real time inside the calls that do wake someone, by caller. */
static struct { uintptr_t from; Handle thread; unsigned n; u64 cpu, wall; } s_cost[64];
static int cost_on(void) { static int on = -1; if (on < 0) on = getenv("NX_WAKE_COST") != NULL; return on; }
static int wake(pthread_cond_t* c, int (*real)(pthread_cond_t*), uintptr_t from)
{
    if (nobody(c)) return 0;
    if (!cost_on()) return real(c);
    const Handle h = threadGetCurHandle();
    const u64 cpu = ticks_of(h), wall = armGetSystemTick();
    const int rc = real(c);
    const u64 w = armGetSystemTick() - wall, p = ticks_of(h) - cpu;
    for (int i = 0; i < 64; ++i) {
        uintptr_t none = 0;
        if (s_cost[i].from != from && !(s_cost[i].from == 0 && (__atomic_compare_exchange_n(&s_cost[i].from, &none, from, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST) || none == from))) continue;
        s_cost[i].thread = h;
        __atomic_add_fetch(&s_cost[i].n, 1, __ATOMIC_RELAXED); __atomic_add_fetch(&s_cost[i].cpu, p, __ATOMIC_RELAXED); __atomic_add_fetch(&s_cost[i].wall, w, __ATOMIC_RELAXED);
        break;
    }
    return rc;
}
void nx_wake_cost_report(void)
{
    extern const char _start[];
    for (int i = 0; i < 64 && s_cost[i].from; ++i)
        fprintf(stderr, "[wake-cost] +0x%llX n=%u cpu_us=%.1f wall_us=%.1f total_cpu_ms=%.0f\n", (unsigned long long)(s_cost[i].from - (uintptr_t)_start), s_cost[i].n,
                (double)armTicksToNs(s_cost[i].cpu) / 1e3 / s_cost[i].n, (double)armTicksToNs(s_cost[i].wall) / 1e3 / s_cost[i].n, (double)armTicksToNs(s_cost[i].cpu) / 1e6);
}
int __wrap_pthread_cond_signal(pthread_cond_t* c)    { return wake(c, __real_pthread_cond_signal, (uintptr_t)__builtin_return_address(0)); }
int __wrap_pthread_cond_broadcast(pthread_cond_t* c) { return wake(c, __real_pthread_cond_broadcast, (uintptr_t)__builtin_return_address(0)); }
int __wrap_pthread_cond_wait(pthread_cond_t* c, pthread_mutex_t* m)
{
    unsigned* n = waiters(c);
    __atomic_add_fetch(n, 1, __ATOMIC_SEQ_CST);
    const u64 from = armGetSystemTick();
    const int rc = __real_pthread_cond_wait(c, m);
    waited(from);
    s_ran_since = 0;
    __atomic_sub_fetch(n, 1, __ATOMIC_SEQ_CST);
    return rc;
}
int __wrap_pthread_cond_timedwait(pthread_cond_t* c, pthread_mutex_t* m, const struct timespec* until)
{
    unsigned* n = waiters(c);
    __atomic_add_fetch(n, 1, __ATOMIC_SEQ_CST);
    const u64 from = armGetSystemTick();
    const int rc = __real_pthread_cond_timedwait(c, m, until);
    waited(from);
    s_ran_since = 0;
    __atomic_sub_fetch(n, 1, __ATOMIC_SEQ_CST);
    return rc;
}
void nx_signals_report(void)
{
    static unsigned long long signals, skipped;
    static unsigned gave;
    fprintf(stderr, "[switch-wake] signals=%llu without_waiter=%llu gave_way=%u\n", s_signals - signals, s_skipped - skipped, s_gave_way - gave);
    gave = s_gave_way;
    signals = s_signals; skipped = s_skipped;
}
uint64_t nx_ticks_now(void) { return armGetSystemTick(); }
