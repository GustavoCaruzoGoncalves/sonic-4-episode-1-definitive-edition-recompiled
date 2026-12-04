#ifdef PS3_NATIVE_STRICT
#include "native_scheduler.h"
#else
#define ppu_scheduler_block_current() ((void)0)
#endif
/* ps3recomp - Kernel condition variables.
 *
 * The kernel commits a waiter before releasing its guest mutex. A host CV
 * alone does not retain a signal delivered between syscall entry and parking.
 * Keep explicit wait records under a separate lock; signals never need the
 * guest mutex, and a later waiter cannot steal an earlier waiter's wakeup.
 */
#include "sys_cond.h"
#include "sys_ppu_thread.h"   /* ppu_thread_note_block */
#include "sys_timer.h"        /* lv2_usec_deadline: QPC deadline for timed waits */
#include "../memory/vm.h"
#include "../ppu/ppu_memory.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#ifdef PS3_NATIVE_STRICT
extern int ps3_native_guest_range_backed(uint32_t, uint32_t);
extern void ppu_write_coherent(uint32_t, const void*, uint32_t);
extern void ps3_native_stop(void);
#endif

struct sys_cond_waiter {
    struct sys_cond_waiter* next;
    int signalled;
    uint64_t tid;
};

sys_cond_info g_sys_conds[SYS_COND_MAX];
uint32_t g_cond_id_addr[SYS_COND_MAX + 1];

#ifdef _WIN32
static SRWLOCK s_table_lock = SRWLOCK_INIT;
static void table_lock(void) { AcquireSRWLockExclusive(&s_table_lock); }
static void table_unlock(void) { ReleaseSRWLockExclusive(&s_table_lock); }
static void cond_lock(sys_cond_info* c) { EnterCriticalSection(&c->signal_lock); }
static void cond_unlock(sys_cond_info* c) { LeaveCriticalSection(&c->signal_lock); }
static void cond_wake(sys_cond_info* c) { WakeAllConditionVariable(&c->cv); }
static void guest_lock(sys_mutex_info* m) { EnterCriticalSection(&m->cs); }
static void guest_unlock(sys_mutex_info* m) { LeaveCriticalSection(&m->cs); }

/* Milliseconds left to a lv2_usec_deadline() deadline, rounded UP (a timed wait
 * must not return before the guest's timeout); 0 once it has passed. */
static DWORD cond_ms_until(int64_t deadline)
{
    LARGE_INTEGER f, now;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&now);
    if (now.QuadPart >= deadline) return 0;
    const uint64_t left = (uint64_t)(deadline - now.QuadPart), q = (uint64_t)f.QuadPart;
    const uint64_t ms = (left / q) * 1000ull + ((left % q) * 1000ull + q - 1) / q;
    return ms >= (uint64_t)INFINITE ? (DWORD)(INFINITE - 1) : (DWORD)ms;
}
#else
static pthread_mutex_t s_table_lock = PTHREAD_MUTEX_INITIALIZER;
static void table_lock(void) { pthread_mutex_lock(&s_table_lock); }
static void table_unlock(void) { pthread_mutex_unlock(&s_table_lock); }
static void cond_lock(sys_cond_info* c) { pthread_mutex_lock(&c->signal_lock); }
static void cond_unlock(sys_cond_info* c) { pthread_mutex_unlock(&c->signal_lock); }
static void cond_wake(sys_cond_info* c) { pthread_cond_broadcast(&c->cv); }
static void guest_lock(sys_mutex_info* m) { pthread_mutex_lock(&m->mtx); }
static void guest_unlock(sys_mutex_info* m) { pthread_mutex_unlock(&m->mtx); }
#endif

/* Lock ordering is table -> condition. No caller holds the condition lock
 * while acquiring a guest mutex. Native locks survive slot recycling. */
static sys_cond_info* acquire_cond(uint32_t id, int kernel_lw)
{
    if (!id || id > SYS_COND_MAX) return NULL;
    table_lock();
    sys_cond_info* c = &g_sys_conds[id - 1];
    if (!c->active || c->kernel_lw != kernel_lw) { table_unlock(); return NULL; }
    cond_lock(c);
    table_unlock();
    return c;
}

static int64_t create_cond(ppu_context* ctx, int kernel_lw)
{
    uint32_t out = LV2_ARG_PTR(ctx, 0);
    uint32_t mid = LV2_ARG_U32(ctx, 1);
    uint32_t attr = kernel_lw ? 0 : LV2_ARG_PTR(ctx, 2);
    uint32_t protocol = 0;
#ifdef PS3_NATIVE_STRICT
    // 4.93 0x320D8 obtains the lwmutex protocol, not its ownership or a
    // retained reference. The original client owns the guest control object.
    if (kernel_lw) {
        int32_t result = sys_mutex_lwcond_protocol(mid, &protocol);
        if (result) return result;
    }
    if (ctx->gpr[3] > UINT32_MAX || !out || !ps3_native_guest_range_backed(out, 4) ||
        (!kernel_lw && (ctx->gpr[5] > UINT32_MAX || !attr ||
        !ps3_native_guest_range_backed(attr, 24)))) return (int32_t)CELL_EFAULT;
    if (!kernel_lw && (vm_read32(attr) != 0x200 || vm_read32(attr + 4) || vm_read64(attr + 8))) {
        fprintf(stderr, "[native-blocked] shared or IPC kernel condition requires implementation\n");
        fflush(stderr); ps3_native_stop();
    }
#endif
    table_lock();
    for (unsigned i = 0; i < SYS_COND_MAX; ++i) {
        sys_cond_info* c = &g_sys_conds[i];
        if (c->active) continue;
        if (!c->initialized) {
#ifdef _WIN32
            InitializeCriticalSection(&c->signal_lock);
            InitializeConditionVariable(&c->cv);
#else
            int rc = pthread_mutex_init(&c->signal_lock, NULL);
            if (rc) { table_unlock(); return (int32_t)CELL_EAGAIN; }
            rc = pthread_cond_init(&c->cv, NULL);
            if (rc) {
                pthread_mutex_destroy(&c->signal_lock);
                table_unlock(); return (int32_t)CELL_EAGAIN;
            }
#endif
            c->initialized = 1;
        }
        int32_t ref = kernel_lw ? CELL_OK : sys_mutex_condition_ref(mid, 1);
        if (ref) { table_unlock(); return ref; }
        c->kernel_lw = kernel_lw;
        c->mutex_id = kernel_lw ? 0 : mid;
        c->protocol = protocol;
        c->lw_control = kernel_lw ? (uint32_t)ctx->gpr[5] : 0;
        c->waiters = NULL;
        memset(c->name, 0, sizeof(c->name));
        /* sys_cond_attribute_t: pshared, flags, ipc_key u64 @0x08, name[8]
         * @0x10. Offset 8 copied the ipc_key into the log name. */
        if (attr) memcpy(c->name, (uint8_t*)vm_to_host(attr) + 0x10, 8);
        if (kernel_lw) for (unsigned j=0; j<8; ++j) c->name[j]=(char)(ctx->gpr[6]>>(56-j*8));
        c->active = 1;
        g_cond_id_addr[i + 1] = out;
        if (out) {
            uint8_t* p = vm_to_host(out);
            uint32_t id = i + 1;
            uint8_t bytes[4] = {(uint8_t)(id >> 24), (uint8_t)(id >> 16), (uint8_t)(id >> 8), (uint8_t)id};
#ifdef PS3_NATIVE_STRICT
            ppu_write_coherent(out, bytes, 4);
#else
            memcpy(p, bytes, 4);
#endif
        }
        if (getenv("PS3_SYNCLOG") || getenv("YDKJ_SYNCLOG")) {
            char name[9]; memcpy(name, c->name, 8); name[8] = 0;
            fprintf(stderr, "[SYNC] cond_create id=%u name='%s' mutex=%u id_at=0x%08X lr=0x%08X\n",
                    i + 1, name, mid, out, (uint32_t)ctx->lr);
        }
        table_unlock();
        return CELL_OK;
    }
    table_unlock();
    return (int32_t)CELL_EAGAIN;
}

int64_t sys_cond_create(ppu_context* ctx) { return create_cond(ctx, 0); }
static int64_t destroy_cond(ppu_context* ctx, int kernel_lw)
{
    uint32_t id = LV2_ARG_U32(ctx, 0);
    if (!id || id > SYS_COND_MAX) return (int32_t)CELL_ESRCH;
    table_lock();
    sys_cond_info* c = &g_sys_conds[id - 1];
    if (!c->active || c->kernel_lw != kernel_lw) { table_unlock(); return (int32_t)CELL_ESRCH; }
    cond_lock(c);
    int32_t result = CELL_OK;
    if (c->waiters) result = (int32_t)CELL_EBUSY;
    else {
        result = kernel_lw ? CELL_OK : sys_mutex_condition_ref(c->mutex_id, -1);
        if (!result) { c->active = 0; g_cond_id_addr[id] = 0; }
    }
    cond_unlock(c);
    table_unlock();
    return result;
}
int64_t sys_cond_destroy(ppu_context* ctx) { return destroy_cond(ctx, 0); }
#ifdef PS3_NATIVE_STRICT
static int64_t kernel_lwcond_create(ppu_context* ctx) { return create_cond(ctx, 1); }
static int64_t kernel_lwcond_destroy(ppu_context* ctx) { return destroy_cond(ctx, 1); }
static int64_t kernel_lwcond_signal_all(ppu_context* ctx)
{
    sys_cond_info* c = acquire_cond((uint32_t)ctx->gpr[3], 1);
    if (!c) return (int32_t)CELL_ESRCH;
    if ((uint32_t)ctx->gpr[5] != 1) {
        cond_unlock(c);
        fprintf(stderr,"[native-blocked] lwcond broadcast mode requires audit\n");
        fflush(stderr); ps3_native_stop();
    }
    uint32_t protocol;
    int32_t result=sys_mutex_lwcond_protocol((uint32_t)ctx->gpr[4], &protocol);
    if (!result && c->waiters) {
        cond_unlock(c);
        fprintf(stderr,"[native-blocked] lwcond broadcast requires transfer to the mutex queue\n");
        fflush(stderr); ps3_native_stop();
    }
    // 4.93 0x32394 -> 0x31944 counts the actual transferred waiters. An
    // empty condition returns zero and retains no credit for a later waiter.
    cond_unlock(c);
    return result;
}
#endif

int64_t sys_cond_wait(ppu_context* ctx)
{
    ppu_thread_note_block(ctx->thread_id);   /* PS3_PRIO_START */
    uint64_t timeout = LV2_ARG_U64(ctx, 1);
    /* Preserve upstream's opt-in wait diagnostics across the waiter rewrite. */
    const char* peek = getenv("PS3_COND_PEEK");
    if (peek) {
        uint32_t ea = (uint32_t)strtoul(peek, NULL, 16);
        if (ea) {
            const uint8_t* p = vm_to_host(ea);
            uint32_t value = ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
                             ((uint32_t)p[2] << 8) | p[3];
            fprintf(stderr, "[PEEK] [0x%08X]=%u (0x%08X) at cond_wait(cond=%u)\n",
                    ea, value, value, LV2_ARG_U32(ctx, 0));
        }
    }
#ifdef _WIN32
    const char* spurious = getenv("PS3_COND_SPURIOUS_MS");
    long probe_ms = spurious ? atol(spurious) : 0;
    if (probe_ms > 0 && !timeout) timeout = (uint64_t)probe_ms * 1000;
#endif
    if (timeout > ((1ull << 48) - 1)) timeout = (1ull << 48) - 1;
#ifdef _WIN32
    /* The QPC deadline below multiplies by the counter frequency in 64 bits;
     * past 2^40 us (12.7 days) that wraps, and nobody waits that long and
     * returns: treat it as infinite. */
    if (timeout > (1ull << 40)) timeout = 0;
#endif
    sys_cond_info* c = acquire_cond(LV2_ARG_U32(ctx, 0), 0);
    if (!c) return (int32_t)CELL_ESRCH;
    sys_mutex_info* m = &g_sys_mutexes[c->mutex_id - 1];
    if (!m->active) { cond_unlock(c); return (int32_t)CELL_ESRCH; }
#ifndef PS3_NATIVE_STRICT
    if (m->owner_tid != ctx->thread_id || m->lock_count <= 0) {
        cond_unlock(c); return (int32_t)CELL_EPERM;
    }
#endif
    struct sys_cond_waiter waiter = {NULL, 0, ctx->thread_id};
    struct sys_cond_waiter** tail = &c->waiters;
    while (*tail) tail = &(*tail)->next;
    *tail = &waiter;
#ifdef PS3_NATIVE_STRICT
    int depth = 0;
    int32_t released = sys_mutex_condition_release(ctx, c->mutex_id, &depth);
    if (released) { *tail = NULL; cond_unlock(c); return released; }
#else
    int depth = m->lock_count;
    m->owner_tid = 0;
    m->lock_count = 0;
    for (int i = 0; i < depth; ++i) guest_unlock(m);
#endif

    int32_t result = CELL_OK;
#ifdef _WIN32
    /* The timeout runs on the QPC. GetTickCount64 advances in system-timer
     * ticks (up to 15.6 ms), so measuring a 1 ms timeout with it came back up
     * to a tick late. The slice handed to the condition variable is rounded up
     * to whole milliseconds, so a wait never ends before the guest's timeout. */
    const int64_t deadline = timeout ? lv2_usec_deadline(timeout) : 0;
    while (!waiter.signalled) {
        ppu_scheduler_block_current();
        DWORD ms = INFINITE;
        if (timeout) {
            ms = cond_ms_until(deadline);
            if (ms == 0) { result = (int32_t)CELL_ETIMEDOUT; break; }
        }
        BOOL ok = SleepConditionVariableCS(&c->cv, &c->signal_lock, ms);
        if (!ok && GetLastError() != ERROR_TIMEOUT && !waiter.signalled) {
            result = (int32_t)CELL_EFAULT; break;
        }
    }
#else
    struct timespec deadline;
    if (timeout) {
        clock_gettime(CLOCK_REALTIME, &deadline);
        deadline.tv_sec += (time_t)(timeout / 1000000);
        deadline.tv_nsec += (long)((timeout % 1000000) * 1000);
        if (deadline.tv_nsec >= 1000000000L) {
            deadline.tv_sec++; deadline.tv_nsec -= 1000000000L;
        }
    }
    while (!waiter.signalled) {
        ppu_scheduler_block_current();
        int rc = timeout ? pthread_cond_timedwait(&c->cv, &c->signal_lock, &deadline)
                         : pthread_cond_wait(&c->cv, &c->signal_lock);
        if (rc && !waiter.signalled) {
            result = (int32_t)(rc == ETIMEDOUT ? CELL_ETIMEDOUT : CELL_EFAULT);
            break;
        }
    }
#endif
    struct sys_cond_waiter** link = &c->waiters;
    while (*link != &waiter) link = &(*link)->next;
    *link = waiter.next;
#ifdef PS3_NATIVE_STRICT
    const uint32_t retained_mutex = c->mutex_id;
    if (sys_mutex_condition_ref(retained_mutex, 1) != CELL_OK) ps3_native_stop();
#endif
    cond_unlock(c);
#ifdef PS3_NATIVE_STRICT
    ppu_scheduler_checkpoint(ctx->thread_id);
    ppu_context reacquire = *ctx;
    reacquire.gpr[3] = retained_mutex; reacquire.gpr[4] = 0;
    for (int i = 0; i < depth; ++i) {
        if (sys_mutex_lock(&reacquire) != CELL_OK) {
            fprintf(stderr, "[native-blocked] condition failed to reacquire its retained mutex\n");
            fflush(stderr); ps3_native_stop();
        }
    }
    sys_mutex_condition_ref(retained_mutex, -1);
#else
    /* Re-acquiring counts as waiting on the mutex (sys_mutex_destroy). */
    __atomic_add_fetch(&m->waiters, 1, __ATOMIC_SEQ_CST);
    for (int i = 0; i < depth; ++i) guest_lock(m);
    __atomic_sub_fetch(&m->waiters, 1, __ATOMIC_SEQ_CST);
    m->owner_tid = ctx->thread_id;
    m->lock_count = depth;
#endif
    return result;
}

static int64_t signal_cond(uint32_t id, int all)
{
    sys_cond_info* c = acquire_cond(id, 0);
    if (!c) return (int32_t)CELL_ESRCH;
#ifdef PS3_NATIVE_STRICT
    unsigned pending=0;
    for (struct sys_cond_waiter* w=c->waiters;w;w=w->next) pending+=!w->signalled;
    if (!all && pending>1 && g_sys_mutexes[c->mutex_id-1].protocol!=SYS_SYNC_FIFO) {
        fprintf(stderr,"[native-blocked] condition priority waiter selection requires implementation\n");
        fflush(stderr); ps3_native_stop();
    }
#endif
    int selected = 0;
    for (struct sys_cond_waiter* w = c->waiters; w; w = w->next) {
        if (w->signalled) continue;
        w->signalled = 1;
#ifdef PS3_NATIVE_STRICT
        ppu_scheduler_wake(w->tid);
#endif
        selected = 1;
        if (!all) break;
    }
    /* Broadcast the host CV: only selected records return to the guest.
     * Waking an arbitrary host waiter could leave the selected one asleep. */
    if (selected) cond_wake(c);
    cond_unlock(c);
    return CELL_OK;
}

int64_t sys_cond_signal(ppu_context* ctx) { return signal_cond(LV2_ARG_U32(ctx, 0), 0); }
int64_t sys_cond_signal_all(ppu_context* ctx) { return signal_cond(LV2_ARG_U32(ctx, 0), 1); }

/* Preserve upstream's current broadcast fallback for signal_to. */
int64_t sys_cond_signal_to(ppu_context* ctx) { return signal_cond(LV2_ARG_U32(ctx, 0), 1); }

void sys_cond_init(lv2_syscall_table* tbl)
{
    /* Static storage starts empty. Registration must not memset live locks. */
    lv2_syscall_register(tbl, SYS_COND_CREATE, sys_cond_create);
    lv2_syscall_register(tbl, SYS_COND_DESTROY, sys_cond_destroy);
    lv2_syscall_register(tbl, SYS_COND_WAIT, sys_cond_wait);
    lv2_syscall_register(tbl, SYS_COND_SIGNAL, sys_cond_signal);
    lv2_syscall_register(tbl, SYS_COND_SIGNAL_ALL, sys_cond_signal_all);
    lv2_syscall_register(tbl, SYS_COND_SIGNAL_TO, sys_cond_signal_to);
#ifdef PS3_NATIVE_STRICT
    lv2_syscall_register(tbl, 111, kernel_lwcond_create);
    lv2_syscall_register(tbl, 112, kernel_lwcond_destroy);
    lv2_syscall_register(tbl, 116, kernel_lwcond_signal_all);
#endif
}
