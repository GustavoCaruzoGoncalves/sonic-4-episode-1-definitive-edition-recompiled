#ifdef PS3_NATIVE_STRICT
#include "native_scheduler.h"
#else
#define ppu_scheduler_block_current() ((void)0)
#endif
/*
 * ps3recomp - Kernel mutex syscalls (implementation)
 */

#include "sys_mutex.h"
#include "../platform/darwin_compat.h"
#include "sys_timer.h"   /* lv2_usec_deadline: sub-ms timed waits */
#include "sys_ppu_thread.h"
#include "../memory/vm.h"
#include "../ppu/ppu_memory.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>   /* getenv */
#ifdef PS3_NATIVE_STRICT
extern int ps3_native_guest_range_backed(uint32_t, uint32_t);
extern void ppu_write_coherent(uint32_t, const void*, uint32_t);
extern void ps3_native_stop(void);
#endif
#ifndef _WIN32
#include <unistd.h>   /* sleep: MUTEX_WATCH=2 reporter */
#include <sched.h>
#endif

/* ---------------------------------------------------------------------------
 * Globals
 * -----------------------------------------------------------------------*/
sys_mutex_info g_sys_mutexes[SYS_MUTEX_MAX];

#ifdef _WIN32
static SRWLOCK s_mtx_table_lock = SRWLOCK_INIT;
#else
static pthread_mutex_t  s_mtx_table_lock = PTHREAD_MUTEX_INITIALIZER;
#endif

static void mtx_table_lock(void)
{
#ifdef _WIN32
    AcquireSRWLockExclusive(&s_mtx_table_lock);
#else
    pthread_mutex_lock(&s_mtx_table_lock);
#endif
}

static void mtx_table_unlock(void)
{
#ifdef _WIN32
    ReleaseSRWLockExclusive(&s_mtx_table_lock);
#else
    pthread_mutex_unlock(&s_mtx_table_lock);
#endif
}

static int mtx_find_free(void)
{
    for (int i = 0; i < SYS_MUTEX_MAX; i++) {
        if (!g_sys_mutexes[i].active)
            return i;
    }
    return -1;
}

int32_t sys_mutex_condition_ref(uint32_t id, int delta)
{
    if (!id || id > SYS_MUTEX_MAX) return (int32_t)CELL_ESRCH;
    mtx_table_lock();
    sys_mutex_info* m = &g_sys_mutexes[id - 1];
    int32_t result = CELL_OK;
    if (!m->active || m->kernel_lw) result = (int32_t)CELL_ESRCH;
    else if (delta > 0) ++m->cond_count;
    else if (m->cond_count) --m->cond_count;
    else result = (int32_t)CELL_EINVAL;
    mtx_table_unlock();
    return result;
}

/* Byteswap helper for writing u32 to guest memory */
static void write_be32(uint32_t addr, uint32_t val)
{
    uint32_t* p = (uint32_t*)vm_to_host(addr);
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__ || defined(_WIN32)
    val = ((val >> 24) & 0xFF) | ((val >> 8) & 0xFF00) |
          ((val <<  8) & 0xFF0000) | ((val << 24) & 0xFF000000u);
#endif
#ifdef PS3_NATIVE_STRICT
    ppu_write_coherent(addr, &val, 4);
#else
    *p = val;
#endif
}

/* ---------------------------------------------------------------------------
 * sys_mutex_create
 *
 * r3 = pointer to receive mutex ID (u32*)
 * r4 = pointer to attribute struct
 * -----------------------------------------------------------------------*/
int64_t sys_mutex_create(ppu_context* ctx)
{
    uint32_t id_out_addr = LV2_ARG_PTR(ctx, 0);
    uint32_t attr_addr   = LV2_ARG_PTR(ctx, 1);
    uint64_t ipc_key = 0;
    uint32_t ipc_flags = 1;

#ifdef PS3_NATIVE_STRICT
    if (ctx->gpr[3] > UINT32_MAX || ctx->gpr[4] > UINT32_MAX ||
        !id_out_addr || !attr_addr ||
        !ps3_native_guest_range_backed(id_out_addr, 4) ||
        !ps3_native_guest_range_backed(attr_addr, 40))
        return (int64_t)(int32_t)CELL_EFAULT;
    uint32_t protocol = vm_read32(attr_addr);
    uint32_t recursive = vm_read32(attr_addr + 4);
    if (protocol < SYS_SYNC_FIFO || protocol > SYS_SYNC_PRIORITY_INHERIT ||
        (recursive != SYS_SYNC_RECURSIVE && recursive != SYS_SYNC_NOT_RECURSIVE))
        return (int64_t)(int32_t)CELL_EINVAL;
    const uint32_t pshared = vm_read32(attr_addr + 8);
    if (vm_read32(attr_addr + 12) != 0x2000 ||
        (pshared != 0x200 && (pshared != 0x100 ||
         (vm_read32(attr_addr + 24) != 1 && vm_read32(attr_addr + 24) != 2)))) {
        fprintf(stderr, "[native-blocked] shared or adaptive LV2 mutex requires implementation pshared=0x%X adaptive=0x%X key=0x%llX flags=0x%X protocol=%u recursive=0x%X lr=0x%llX\n",
                vm_read32(attr_addr + 8), vm_read32(attr_addr + 12), (unsigned long long)vm_read64(attr_addr + 16),
                vm_read32(attr_addr + 24), protocol, recursive, (unsigned long long)ctx->lr);
        fflush(stderr); ps3_native_stop();
    }
    if (pshared == 0x100) {
        ipc_key = vm_read64(attr_addr + 16);
        ipc_flags = vm_read32(attr_addr + 24);
        if (!ipc_key) return (int64_t)(int32_t)CELL_EINVAL;
    }
#endif

    mtx_table_lock();

    /* 4.93 0x20C90 -> 0x2E2A8: a missing open-only key returns ESRCH
     * without allocating or publishing a handle. Existing imports need aliases. */
    if (ipc_key) for (int i = 0; i < SYS_MUTEX_MAX; ++i) {
        if (g_sys_mutexes[i].active && !g_sys_mutexes[i].kernel_lw && g_sys_mutexes[i].ipc_key == ipc_key) {
            mtx_table_unlock();
#ifdef PS3_NATIVE_STRICT
            if (ipc_flags == 2) {
                fprintf(stderr,"[native-blocked] named mutex import requires process-owned handle aliases\n");
                fflush(stderr);ps3_native_stop();
            }
#endif
            return (int64_t)(int32_t)CELL_EEXIST;
        }
    }
    if (ipc_key && ipc_flags == 2) { mtx_table_unlock(); return (int32_t)CELL_ESRCH; }

    int slot = mtx_find_free();
    if (slot < 0) {
        mtx_table_unlock();
        return (int64_t)(int32_t)CELL_EAGAIN;
    }

    sys_mutex_info* m = &g_sys_mutexes[slot];
    memset(m, 0, sizeof(*m));
    m->ipc_key = ipc_key;

    /* Read attributes from guest memory */
    if (attr_addr != 0) {
        uint8_t* attr_raw = (uint8_t*)vm_to_host(attr_addr);
        /* protocol is at offset 0 (u32 BE) */
        uint32_t proto_be;
        memcpy(&proto_be, attr_raw + 0, 4);
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__ || defined(_WIN32)
        proto_be = ((proto_be >> 24) & 0xFF) | ((proto_be >> 8) & 0xFF00) |
                   ((proto_be << 8) & 0xFF0000) | ((proto_be << 24) & 0xFF000000u);
#endif
        m->protocol = proto_be;

        /* recursive flag at offset 4 (u32 BE) */
        uint32_t rec_be;
        memcpy(&rec_be, attr_raw + 4, 4);
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__ || defined(_WIN32)
        rec_be = ((rec_be >> 24) & 0xFF) | ((rec_be >> 8) & 0xFF00) |
                 ((rec_be << 8) & 0xFF0000) | ((rec_be << 24) & 0xFF000000u);
#endif
        m->recursive = (rec_be == SYS_SYNC_RECURSIVE) ? 1 : 0;

        /* name at offset 0x20: sys_mutex_attribute_t is protocol, recursive,
         * pshared, adaptive (4 x u32), ipc_key u64 @0x10, flags @0x18, pad
         * @0x1C, name[8] @0x20. Offset 24 read flags + pad. */
        memcpy(m->name, attr_raw + 0x20, 8);
    }

    /* Initialize host mutex */
#ifdef _WIN32
    InitializeCriticalSection(&m->cs);
    m->wait_handle = CreateEventA(NULL, FALSE, TRUE, NULL);
    if (!m->wait_handle) {
        DeleteCriticalSection(&m->cs);
        mtx_table_unlock();
        return (int64_t)(int32_t)CELL_ENOMEM;
    }
#else
    {
        pthread_mutexattr_t mattr;
        pthread_mutexattr_init(&mattr);
        if (m->recursive) {
            pthread_mutexattr_settype(&mattr, PTHREAD_MUTEX_RECURSIVE);
        } else {
            pthread_mutexattr_settype(&mattr, PTHREAD_MUTEX_ERRORCHECK);
        }
        int rc = pthread_mutex_init(&m->mtx, &mattr);
        pthread_mutexattr_destroy(&mattr);
        if (rc) {
            mtx_table_unlock();
            return (int64_t)(int32_t)CELL_ENOMEM;
        }
    }
#endif

    /* Write mutex ID (slot + 1) to guest */
    uint32_t mutex_id = (uint32_t)(slot + 1);
    m->active = 1;
    if (id_out_addr != 0) {
        write_be32(id_out_addr, mutex_id);
    }

    mtx_table_unlock();
    return CELL_OK;
}

/* ---------------------------------------------------------------------------
 * sys_mutex_destroy
 *
 * r3 = mutex_id
 * -----------------------------------------------------------------------*/
int64_t sys_mutex_destroy(ppu_context* ctx)
{
    uint32_t mutex_id = LV2_ARG_U32(ctx, 0);

    if (mutex_id == 0 || mutex_id > SYS_MUTEX_MAX)
        return (int64_t)(int32_t)CELL_ESRCH;

    mtx_table_lock();

    sys_mutex_info* m = &g_sys_mutexes[mutex_id - 1];
    if (!m->active || m->kernel_lw) {
        mtx_table_unlock();
        return (int64_t)(int32_t)CELL_ESRCH;
    }

    if (m->cond_count) {
        mtx_table_unlock();
        return (int64_t)(int32_t)CELL_EPERM;
    }

    /* lv2 refuses to destroy a mutex that is held or has waiters (EBUSY).
     * Destroying it anyway freed the host mutex under a thread blocked on it,
     * and the next sys_mutex_create in the same slot initialised a new one
     * over it: everyone else then used the new mutex and the blocked thread
     * waited on the dead one for good. */
    if (m->lock_count > 0 || __atomic_load_n(&m->waiters, __ATOMIC_SEQ_CST) > 0) {
        static int n = 0;
        if (n++ < 16)
            fprintf(stderr, "[mutex] destroy of mutex %u '%.8s' refused: owner tid=%llu "
                    "count=%d waiters=%d (EBUSY)\n", mutex_id, m->name,
                    (unsigned long long)m->owner_tid, m->lock_count,
                    __atomic_load_n(&m->waiters, __ATOMIC_SEQ_CST));
        mtx_table_unlock();
        return (int64_t)(int32_t)CELL_EBUSY;
    }

#ifdef _WIN32
    DeleteCriticalSection(&m->cs);
    if (m->wait_handle) CloseHandle(m->wait_handle);
#else
    pthread_mutex_destroy(&m->mtx);
#endif

    m->active = 0;
    mtx_table_unlock();
    return CELL_OK;
}

/* ---------------------------------------------------------------------------
 * sys_mutex_lock
 *
 * r3 = mutex_id
 * r4 = timeout_usec (0 = infinite)
 * -----------------------------------------------------------------------*/
#ifndef _WIN32
/* MUTEX_WATCH=2 bookkeeping: who is blocked on which mutex since when. */
#define MUTEX_WATCH_SLOTS 64
static struct { volatile int used; uint64_t tid; uint32_t id, lr; struct timespec t0; }
    s_mw[MUTEX_WATCH_SLOTS];

static void* mutex_watch_reporter(void* arg)
{
    (void)arg;
    for (;;) {
        sleep(5);
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        for (int i = 0; i < MUTEX_WATCH_SLOTS; i++) {
            if (!s_mw[i].used) continue;
            long waited = (long)(now.tv_sec - s_mw[i].t0.tv_sec);
            if (waited < 5) continue;
            const sys_mutex_info* m = &g_sys_mutexes[s_mw[i].id - 1];
            fprintf(stderr, "[mutex] tid=%llu blocked %lds on mutex %u '%.8s' lr=0x%08X; "
                    "owner tid=%llu count=%d\n",
                    (unsigned long long)s_mw[i].tid, waited, s_mw[i].id, m->name,
                    s_mw[i].lr, (unsigned long long)m->owner_tid, m->lock_count);
        }
    }
    return NULL;
}

static int mutex_watch_enter(uint64_t tid, uint32_t id, uint32_t lr)
{
    static int started = 0;
    if (!__atomic_exchange_n(&started, 1, __ATOMIC_SEQ_CST)) {
        pthread_t t;
        if (pthread_create(&t, NULL, mutex_watch_reporter, NULL) == 0) pthread_detach(t);
    }
    for (int i = 0; i < MUTEX_WATCH_SLOTS; i++) {
        int expected = 0;
        if (__atomic_compare_exchange_n(&s_mw[i].used, &expected, 2, 0,
                                        __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
            s_mw[i].tid = tid; s_mw[i].id = id; s_mw[i].lr = lr;
            clock_gettime(CLOCK_MONOTONIC, &s_mw[i].t0);
            __atomic_store_n(&s_mw[i].used, 1, __ATOMIC_SEQ_CST);
            return i;
        }
    }
    return -1;
}

static void mutex_watch_leave(int slot)
{
    if (slot >= 0) __atomic_store_n(&s_mw[slot].used, 0, __ATOMIC_SEQ_CST);
}
#endif

#ifdef PS3_NATIVE_STRICT
struct sys_mutex_waiter {
    struct sys_mutex_waiter* next;
    uint64_t tid;
    uint32_t lw_signal;
};
#ifdef _WIN32
static CONDITION_VARIABLE s_mtx_changed = CONDITION_VARIABLE_INIT;
static void strict_mutex_wake(void) { WakeAllConditionVariable(&s_mtx_changed); }
#else
static pthread_cond_t s_mtx_changed = PTHREAD_COND_INITIALIZER;
static void strict_mutex_wake(void) { pthread_cond_broadcast(&s_mtx_changed); }
#endif

static struct sys_mutex_waiter* strict_mutex_first(sys_mutex_info* m)
{
    struct sys_mutex_waiter* best = m->pending;
    if (m->protocol == SYS_SYNC_FIFO) return best;
    int32_t best_priority = INT32_MAX;
    for (struct sys_mutex_waiter* w = m->pending; w; w = w->next) {
        int32_t priority;
        if (!ppu_thread_priority(w->tid, &priority)) {
            fprintf(stderr, "[native-blocked] mutex waiter has no guest priority\n");
            fflush(stderr); ps3_native_stop();
        }
        if (priority < best_priority) { best = w; best_priority = priority; }
    }
    return best;
}

int32_t sys_mutex_condition_release(ppu_context* ctx, uint32_t id, int* depth)
{
    if (!id || id > SYS_MUTEX_MAX) return (int32_t)CELL_ESRCH;
    mtx_table_lock();
    sys_mutex_info* m = &g_sys_mutexes[id - 1];
    int32_t result = CELL_OK;
    if (!m->active || m->kernel_lw) result = (int32_t)CELL_ESRCH;
    else if (!m->lock_count || m->owner_tid != ctx->thread_id) result = (int32_t)CELL_EPERM;
    else {
        *depth = m->lock_count;
        ppu_scheduler_release(id,m->owner_tid);
        m->lock_count = 0; m->owner_tid = 0;
        if (m->pending) ppu_scheduler_wake(strict_mutex_first(m)->tid);
        strict_mutex_wake();
    }
    mtx_table_unlock();
    return result;
}

static void strict_mutex_pause(int timed, uint64_t remaining)
{
    ppu_scheduler_block_current();
#ifdef _WIN32
                if (timed) {
                    const uint64_t left = remaining;
                    if (left < PS3_TIMEBASE_FREQ / 1000) {
                        mtx_table_unlock(); SwitchToThread(); mtx_table_lock();
                    } else {
                        uint64_t ms = (left / PS3_TIMEBASE_FREQ) * 1000 +
                            ((left % PS3_TIMEBASE_FREQ) * 1000 + PS3_TIMEBASE_FREQ - 1) / PS3_TIMEBASE_FREQ;
                        if (ms >= INFINITE) ms = INFINITE - 1;
                        SleepConditionVariableSRW(&s_mtx_changed, &s_mtx_table_lock, (DWORD)ms, 0);
                    }
                } else SleepConditionVariableSRW(&s_mtx_changed, &s_mtx_table_lock, INFINITE, 0);
#else
                if (timed) {
                    mtx_table_unlock();
                    if (remaining < PS3_TIMEBASE_FREQ / 1000) sched_yield();
                    else { const struct timespec slice = {0, 1000000}; nanosleep(&slice, NULL); }
                    mtx_table_lock();
                } else pthread_cond_wait(&s_mtx_changed, &s_mtx_table_lock);
#endif
}

static int64_t strict_mutex_acquire(ppu_context* ctx, int try_only)
{
    uint32_t id = LV2_ARG_U32(ctx, 0);
    if (!id || id > SYS_MUTEX_MAX) return (int64_t)(int32_t)CELL_ESRCH;
    mtx_table_lock();
    sys_mutex_info* m = &g_sys_mutexes[id - 1];
    int64_t result = CELL_OK;
    if (!m->active || m->kernel_lw) result = (int64_t)(int32_t)CELL_ESRCH;
    else if (!ctx->thread_id) {
        mtx_table_unlock();
        fprintf(stderr, "[native-blocked] LV2 mutex caller has no thread identity\n");
        fflush(stderr); ps3_native_stop();
    }
    else if (m->lock_count && m->owner_tid == ctx->thread_id && !m->recursive)
        result = (int64_t)(int32_t)CELL_EDEADLK;
    else {
        if ((m->lock_count && m->owner_tid != ctx->thread_id) || (!m->lock_count && m->pending)) {
            if (try_only) { mtx_table_unlock(); return (int64_t)(int32_t)CELL_EBUSY; }
            if (m->protocol == SYS_SYNC_PRIORITY_INHERIT && !ppu_scheduler_enabled()) {
                mtx_table_unlock();
                fprintf(stderr, "[native-blocked] contended mutex priority inheritance requires implementation\n");
                fflush(stderr); ps3_native_stop();
            }
            struct sys_mutex_waiter waiter = {NULL, ctx->thread_id};
            struct sys_mutex_waiter** tail = &m->pending;
            while (*tail) tail = &(*tail)->next;
            *tail = &waiter;
            __atomic_add_fetch(&m->waiters, 1, __ATOMIC_SEQ_CST);
            ppu_thread_note_block(ctx->thread_id);
            uint64_t timeout = LV2_ARG_U64(ctx, 1);
            if (timeout > ((1ull << 48) - 1)) timeout = (1ull << 48) - 1;
            const uint64_t start = ppu_timebase_now();
            const uint64_t ticks = (timeout / 1000000) * PS3_TIMEBASE_FREQ +
                ((timeout % 1000000) * PS3_TIMEBASE_FREQ + 999999) / 1000000;
            while (m->lock_count || strict_mutex_first(m) != &waiter) {
                if (m->protocol==SYS_SYNC_PRIORITY_INHERIT) ppu_scheduler_wait_for(ctx->thread_id,m->owner_tid,id);
                const uint64_t elapsed = ppu_timebase_now() - start;
                if (timeout && elapsed >= ticks) { result = (int64_t)(int32_t)CELL_ETIMEDOUT; break; }
                strict_mutex_pause(timeout != 0, ticks - elapsed);
            }
            struct sys_mutex_waiter** link = &m->pending;
            while (*link != &waiter) link = &(*link)->next;
            *link = waiter.next;
            if (m->protocol==SYS_SYNC_PRIORITY_INHERIT) ppu_scheduler_wait_for(ctx->thread_id,0,0);
            __atomic_sub_fetch(&m->waiters, 1, __ATOMIC_SEQ_CST);
            strict_mutex_wake();
            if (result) { mtx_table_unlock(); return result; }
        }
        if (m->lock_count == INT32_MAX) {
            mtx_table_unlock();
            fprintf(stderr, "[native-blocked] LV2 mutex recursion exceeds host counter\n");
            fflush(stderr); ps3_native_stop();
        }
        m->owner_tid = ctx->thread_id;
        ++m->lock_count;
    }
    mtx_table_unlock();
    return result;
}
#endif

int64_t sys_mutex_lock(ppu_context* ctx)
{
#ifdef PS3_NATIVE_STRICT
    return strict_mutex_acquire(ctx, 0);
#endif
    uint32_t mutex_id    = LV2_ARG_U32(ctx, 0);
    uint64_t timeout_us  = LV2_ARG_U64(ctx, 1);
    /* lv2_usec_deadline multiplies by the QPC frequency in 64 bits, which wraps
     * for a timeout past about 1.8e12 us (21 days at 10 MHz) and lands on an
     * arbitrary deadline: 2^63, say, comes out as "already passed" and times
     * out at once. Anything beyond 2^40 us (12.7 days) is indistinguishable
     * from waiting forever, so treat it as that. */
    if (timeout_us > (1ull << 40)) timeout_us = 0;
    if (mutex_id == 0 || mutex_id > SYS_MUTEX_MAX)
        return (int64_t)(int32_t)CELL_ESRCH;

    sys_mutex_info* m = &g_sys_mutexes[mutex_id - 1];
    if (!m->active || m->kernel_lw)
        return (int64_t)(int32_t)CELL_ESRCH;

    uint64_t caller_tid = ctx->thread_id;

    /* Check for deadlock on non-recursive mutex */
    if (!m->recursive && m->owner_tid == caller_tid && m->lock_count > 0) {
        return (int64_t)(int32_t)CELL_EDEADLK;
    }

    __atomic_add_fetch(&m->waiters, 1, __ATOMIC_SEQ_CST);   /* see sys_mutex_destroy */
#ifdef _WIN32
    if (timeout_us == 0) {
        /* Infinite wait */
        EnterCriticalSection(&m->cs);
    } else {
        /* Timed lock via TryEnterCriticalSection to a QPC deadline. The old
         * GetTickCount/Sleep(1) loop measured elapsed time in ~15.6 ms ticks
         * and slept a full tick per retry, overshooting sub-ms timeouts by
         * orders of magnitude. Yield (not Sleep) for sub-ms timeouts so the
         * holder can run; Sleep(1) only for waits long enough to absorb it.
         * Safe to poll: TryEnterCriticalSection's success IS the atomic
         * acquire, so there's no separate signal to miss between polls. */
        int64_t deadline = lv2_usec_deadline(timeout_us);
        while (!TryEnterCriticalSection(&m->cs)) {
            if (lv2_deadline_passed(deadline)) {
                __atomic_sub_fetch(&m->waiters, 1, __ATOMIC_SEQ_CST);
                return (int64_t)(int32_t)CELL_ETIMEDOUT;
            }
            if (timeout_us < 1000) SwitchToThread();
            else                   Sleep(1);
        }
    }
#else
    static int s_watch = -1;
    if (s_watch < 0) { const char* e = getenv("MUTEX_WATCH"); s_watch = e ? atoi(e) : 0; }
    if (timeout_us == 0 && s_watch == 2) {
        /* MUTEX_WATCH=2: the wait stays a real blocking lock (the polling of
         * =1 changes the timing enough to hide some hangs), and a reporter
         * thread names every waiter older than 5 s and the mutex's owner. */
        int slot = mutex_watch_enter(caller_tid, mutex_id, (uint32_t)ctx->lr);
        pthread_mutex_lock(&m->mtx);
        mutex_watch_leave(slot);
    } else if (timeout_us == 0 && s_watch) {
        /* MUTEX_WATCH=1: an infinite lock waits in 5 s slices and says who it
         * is waiting on, so a guest deadlock names its two threads. */
        unsigned waited = 0;
        for (;;) {
            struct timespec ts;
            clock_gettime(CLOCK_REALTIME, &ts);
            ts.tv_sec += 5;
            if (pthread_mutex_timedlock(&m->mtx, &ts) == 0) break;
            waited += 5;
            fprintf(stderr, "[mutex] tid=%llu waiting %us on mutex %u '%.8s' "
                    "owner tid=%llu count=%u lr=0x%08X\n",
                    (unsigned long long)caller_tid, waited, mutex_id, m->name,
                    (unsigned long long)m->owner_tid, (unsigned)m->lock_count,
                    (uint32_t)ctx->lr);
        }
    } else if (timeout_us == 0) {
        pthread_mutex_lock(&m->mtx);
    } else {
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_sec  += (time_t)(timeout_us / 1000000);
        ts.tv_nsec += (long)((timeout_us % 1000000) * 1000);
        if (ts.tv_nsec >= 1000000000L) {
            ts.tv_sec++;
            ts.tv_nsec -= 1000000000L;
        }
        int rc = pthread_mutex_timedlock(&m->mtx, &ts);
        if (rc == ETIMEDOUT) {
            __atomic_sub_fetch(&m->waiters, 1, __ATOMIC_SEQ_CST);
            return (int64_t)(int32_t)CELL_ETIMEDOUT;
        }
    }
#endif
    __atomic_sub_fetch(&m->waiters, 1, __ATOMIC_SEQ_CST);

    m->owner_tid = caller_tid;
    m->lock_count++;
    return CELL_OK;
}

/* ---------------------------------------------------------------------------
 * sys_mutex_trylock
 *
 * r3 = mutex_id
 * -----------------------------------------------------------------------*/
int64_t sys_mutex_trylock(ppu_context* ctx)
{
#ifdef PS3_NATIVE_STRICT
    return strict_mutex_acquire(ctx, 1);
#endif
    uint32_t mutex_id = LV2_ARG_U32(ctx, 0);

    if (mutex_id == 0 || mutex_id > SYS_MUTEX_MAX)
        return (int64_t)(int32_t)CELL_ESRCH;

    sys_mutex_info* m = &g_sys_mutexes[mutex_id - 1];
    if (!m->active || m->kernel_lw)
        return (int64_t)(int32_t)CELL_ESRCH;

    uint64_t caller_tid = ctx->thread_id;

    /* Recursive re-entry. MUST still acquire the host primitive: unlock
     * calls LeaveCriticalSection unconditionally per guest unlock, so every
     * guest lock (including a recursive re-entry) must Enter exactly once
     * or the Enter/Leave pairing breaks: the paired unlock releases the CS
     * while the guest logically still holds the mutex, and the final
     * unlock calls Leave on a non-held CS (undefined behavior, corrupts
     * the CS and causes random forever-blocks on later Enters).
     * EnterCriticalSection by the current owner is itself recursive and
     * never blocks, so this is safe and cheap. */
    if (m->recursive && m->owner_tid == caller_tid && m->lock_count > 0) {
#ifdef _WIN32
        EnterCriticalSection(&m->cs);
#else
        /* Same reasoning, and it applies here: create() gives a recursive
         * guest mutex a PTHREAD_MUTEX_RECURSIVE host mutex, so the owner
         * re-locking it bumps the host recursion count and never blocks.
         * The comment this replaces claimed the host mutex was the default
         * non-recursive kind and skipped the lock, which left one host
         * acquisition behind two guest ones: the first guest unlock then
         * dropped the host mutex entirely and another thread could enter
         * while the guest still believed it held the mutex. */
        pthread_mutex_lock(&m->mtx);
#endif
        m->lock_count++;
        return CELL_OK;
    }

    /* A non-recursive mutex the caller already holds is EDEADLK, as in
     * sys_mutex_lock above. Without this the host try-acquire below SUCCEEDS --
     * a CRITICAL_SECTION (and a recursive pthread mutex) is always re-enterable
     * by its owner -- so the guest was told it had taken a second level of a
     * mutex that has none. */
    if (!m->recursive && m->owner_tid == caller_tid && m->lock_count > 0)
        return (int64_t)(int32_t)CELL_EDEADLK;

#ifdef _WIN32
    if (!TryEnterCriticalSection(&m->cs)) {
        return (int64_t)(int32_t)CELL_EBUSY;
    }
#else
    int rc = pthread_mutex_trylock(&m->mtx);
    if (rc != 0) {
        return (int64_t)(int32_t)CELL_EBUSY;
    }
#endif

    m->owner_tid = caller_tid;
    m->lock_count++;
    return CELL_OK;
}

/* ---------------------------------------------------------------------------
 * sys_mutex_unlock
 *
 * r3 = mutex_id
 * -----------------------------------------------------------------------*/
int64_t sys_mutex_unlock(ppu_context* ctx)
{
#ifdef PS3_NATIVE_STRICT
    uint32_t id = LV2_ARG_U32(ctx, 0);
    if (!id || id > SYS_MUTEX_MAX) return (int64_t)(int32_t)CELL_ESRCH;
    mtx_table_lock();
    sys_mutex_info* locked = &g_sys_mutexes[id - 1];
    int64_t result = CELL_OK;
    if (!locked->active || locked->kernel_lw) result = (int64_t)(int32_t)CELL_ESRCH;
    else if (!locked->lock_count || locked->owner_tid != ctx->thread_id)
        result = (int64_t)(int32_t)CELL_EPERM;
    else {
        if (!--locked->lock_count) {
            ppu_scheduler_release(id,locked->owner_tid);
            locked->owner_tid = 0;
            if (locked->pending) ppu_scheduler_wake(strict_mutex_first(locked)->tid);
            strict_mutex_wake();
        }
    }
    mtx_table_unlock();
    return result;
#endif
    uint32_t mutex_id = LV2_ARG_U32(ctx, 0);

    if (mutex_id == 0 || mutex_id > SYS_MUTEX_MAX)
        return (int64_t)(int32_t)CELL_ESRCH;

    sys_mutex_info* m = &g_sys_mutexes[mutex_id - 1];
    if (!m->active || m->kernel_lw)
        return (int64_t)(int32_t)CELL_ESRCH;

    uint64_t caller_tid = ctx->thread_id;

    if (m->owner_tid != caller_tid) {
        /* Real lv2 returns EPERM for a non-owner unlock (RPCS3
         * sys_mutex.h's lv2_mutex::try_unlock, oracle, no code copied:
         * "if (it.owner != cpu.id) return CELL_EPERM;"), not a made up
         * CELL_EMUTEX_NOT_OWNED code that guest branches on this
         * contract would never match. */
        return (int64_t)(int32_t)CELL_EPERM;
    }

    m->lock_count--;
    if (m->lock_count == 0) {
        m->owner_tid = 0;
    }

#ifdef _WIN32
    LeaveCriticalSection(&m->cs);
#else
    pthread_mutex_unlock(&m->mtx);
#endif

    return CELL_OK;
}

/* ---------------------------------------------------------------------------
 * Registration
 * -----------------------------------------------------------------------*/
#ifdef PS3_NATIVE_STRICT
/* The original user library owns owner/waiter atomics in its 24-byte control.
 * These LV2 objects provide only its sleeping/wakeup channel. */
static sys_mutex_info* kernel_lw_find(uint32_t id)
{
    if (!id || id > SYS_MUTEX_MAX) return NULL;
    sys_mutex_info* m = &g_sys_mutexes[id - 1];
    return m->active && m->kernel_lw ? m : NULL;
}
int32_t sys_mutex_lwcond_protocol(uint32_t id, uint32_t* protocol)
{
    mtx_table_lock();
    sys_mutex_info* m = kernel_lw_find(id);
    if (m) *protocol = m->protocol == 4 ? 2 : m->protocol;
    mtx_table_unlock();
    return m ? CELL_OK : (int32_t)CELL_ESRCH;
}
static int64_t kernel_lw_create(ppu_context* ctx)
{
    const uint32_t protocol = (uint32_t)ctx->gpr[4];
    if (protocol != 1 && protocol != 2 && protocol != 4) return (int32_t)CELL_EINVAL;
    if (ctx->gpr[3] > UINT32_MAX || !ps3_native_guest_range_backed((uint32_t)ctx->gpr[3], 4))
        return (int32_t)CELL_EFAULT;
    mtx_table_lock();
    const int slot = mtx_find_free();
    if (slot < 0) { mtx_table_unlock(); return (int32_t)CELL_EAGAIN; }
    sys_mutex_info* m = &g_sys_mutexes[slot];
    memset(m, 0, sizeof *m);
    m->kernel_lw = 1; m->protocol = protocol;
    m->lw_control = (uint32_t)ctx->gpr[5];
    if ((uint32_t)ctx->gpr[6] & 0x80000000u)
        for (unsigned i = 0; i < 8; ++i) m->name[i] = (char)(ctx->gpr[7] >> (56 - i * 8));
    m->active = 1;
    write_be32((uint32_t)ctx->gpr[3], (uint32_t)slot + 1);
    mtx_table_unlock(); return CELL_OK;
}
static int64_t kernel_lw_destroy(ppu_context* ctx)
{
    mtx_table_lock();
    sys_mutex_info* m = kernel_lw_find((uint32_t)ctx->gpr[3]);
    int32_t result = CELL_OK;
    if (!m) result = (int32_t)CELL_ESRCH;
    else if (m->pending || m->cond_count) result = (int32_t)CELL_EBUSY;
    else m->active = 0; /* An already signaled waiter retains its slot until return. */
    mtx_table_unlock(); return result;
}
static int64_t kernel_lw_lock(ppu_context* ctx)
{
    mtx_table_lock();
    sys_mutex_info* m = kernel_lw_find((uint32_t)ctx->gpr[3]);
    if (!m) { mtx_table_unlock(); return (int32_t)CELL_ESRCH; }
    uint32_t signal = m->lw_signal;
    if (signal) m->lw_signal = 0;
    else {
        if (!ctx->thread_id || m->protocol == 4) {
            mtx_table_unlock();
            fprintf(stderr, "[native-blocked] kernel lwmutex wait requires guest identity and audited retry scheduling\n");
            fflush(stderr); ps3_native_stop();
        }
        struct sys_mutex_waiter waiter = {NULL, ctx->thread_id, 0};
        struct sys_mutex_waiter** tail = &m->pending;
        while (*tail) tail = &(*tail)->next;
        *tail = &waiter;
        __atomic_add_fetch(&m->waiters, 1, __ATOMIC_SEQ_CST);
        ppu_thread_note_block(ctx->thread_id);
        uint64_t timeout = ctx->gpr[4];
        if (timeout > ((1ull << 48) - 1)) timeout = (1ull << 48) - 1;
        const uint64_t start = ppu_timebase_now();
        const uint64_t ticks = (timeout / 1000000) * PS3_TIMEBASE_FREQ +
            ((timeout % 1000000) * PS3_TIMEBASE_FREQ + 999999) / 1000000;
        while (!waiter.lw_signal) {
            const uint64_t elapsed = ppu_timebase_now() - start;
            if (timeout && elapsed >= ticks) {
                struct sys_mutex_waiter** link = &m->pending;
                while (*link != &waiter) link = &(*link)->next;
                *link = waiter.next;
                __atomic_sub_fetch(&m->waiters, 1, __ATOMIC_SEQ_CST);
                mtx_table_unlock(); return (int32_t)CELL_ETIMEDOUT;
            }
            strict_mutex_pause(timeout != 0, ticks - elapsed);
        }
        signal = waiter.lw_signal;
        __atomic_sub_fetch(&m->waiters, 1, __ATOMIC_SEQ_CST);
    }
    mtx_table_unlock();
    return signal & 1 ? CELL_OK : (int32_t)CELL_EBUSY;
}
static int64_t kernel_lw_trylock(ppu_context* ctx)
{
    mtx_table_lock();
    sys_mutex_info* m = kernel_lw_find((uint32_t)ctx->gpr[3]);
    int32_t result = CELL_OK;
    if (!m) result = (int32_t)CELL_ESRCH;
    else if (!(m->lw_signal & 1)) result = (int32_t)CELL_EBUSY;
    else m->lw_signal = 0;
    mtx_table_unlock(); return result;
}
static int64_t kernel_lw_unlock(ppu_context* ctx)
{
    const uint32_t signal = ctx->gpr[11] == SYS_LWMUTEX_UNLOCK2 ? 0x80000000u : 1u;
    mtx_table_lock();
    sys_mutex_info* m = kernel_lw_find((uint32_t)ctx->gpr[3]);
    if (!m) { mtx_table_unlock(); return (int32_t)CELL_ESRCH; }
    if (m->pending) {
        struct sys_mutex_waiter* selected = strict_mutex_first(m);
        struct sys_mutex_waiter** link = &m->pending;
        while (*link != selected) link = &(*link)->next;
        *link = selected->next;
        selected->lw_signal = signal;
        strict_mutex_wake();
    } else m->lw_signal |= signal;
    mtx_table_unlock(); return CELL_OK;
}
#endif

void sys_mutex_init(lv2_syscall_table* tbl)
{
    /* Static descriptors start empty; registration must not reset live locks. */

    lv2_syscall_register(tbl, SYS_MUTEX_CREATE,  sys_mutex_create);
    lv2_syscall_register(tbl, SYS_MUTEX_DESTROY, sys_mutex_destroy);
    lv2_syscall_register(tbl, SYS_MUTEX_LOCK,    sys_mutex_lock);
    lv2_syscall_register(tbl, SYS_MUTEX_TRYLOCK, sys_mutex_trylock);
    lv2_syscall_register(tbl, SYS_MUTEX_UNLOCK,  sys_mutex_unlock);
#ifdef PS3_NATIVE_STRICT
    lv2_syscall_register(tbl, SYS_LWMUTEX_CREATE, kernel_lw_create);
    lv2_syscall_register(tbl, SYS_LWMUTEX_DESTROY, kernel_lw_destroy);
    lv2_syscall_register(tbl, SYS_LWMUTEX_LOCK, kernel_lw_lock);
    lv2_syscall_register(tbl, SYS_LWMUTEX_UNLOCK, kernel_lw_unlock);
    lv2_syscall_register(tbl, SYS_LWMUTEX_TRYLOCK, kernel_lw_trylock);
    lv2_syscall_register(tbl, SYS_LWMUTEX_UNLOCK2, kernel_lw_unlock);
#endif
}
