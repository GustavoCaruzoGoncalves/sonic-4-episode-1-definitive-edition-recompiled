/*
 * ps3_native_scheduler -- PS3 scheduler emulation for Linux
 *
 * Implements the PS3 PPU/SPU thread scheduling primitives on top of
 * pthreads. The AOT-generated code calls these to create, join, and
 * synchronize guest threads.
 */

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <pthread.h>
#include <semaphore.h>
#include <unistd.h>
#include <sys/time.h>
#include <atomic>

#include "ps3emu/ps3types.h"
#include "ps3emu/error_codes.h"

/* ============================================================================
 * Thread management
 * ========================================================================= */

#define PS3_MAX_THREADS 256

struct guest_thread {
    uint32_t id;
    uint32_t entry;
    uint32_t arg;
    uint32_t stack_base;
    uint32_t stack_size;
    int32_t  priority;
    pthread_t host_tid;
    sem_t    ready;
    sem_t    done;
    int      active;
    std::atomic<int32_t> exit_status;
    char     name[32];
};

static guest_thread g_threads[PS3_MAX_THREADS];
static pthread_mutex_t g_thread_lock = PTHREAD_MUTEX_INITIALIZER;
static uint32_t g_next_thread_id = 1;
static bool g_scheduler_initialized = false;

/* Forward declarations */
static guest_thread* thread_by_id(uint32_t tid);

static void* thread_entry(void* arg)
{
    guest_thread* gt = (guest_thread*)arg;
    gt->active = 1;

    /* Signal the creator that we're ready */
    sem_post(&gt->ready);

    /* Run the guest function */
    // The entry point is an OPD: {func, toc}
    // For now, we just mark as done -- actual dispatch is in ppu_loader
    gt->exit_status.store(0, std::memory_order_release);

    /* Notify joiners */
    sem_post(&gt->done);
    gt->active = 0;

    return nullptr;
}

static guest_thread* alloc_thread(void)
{
    pthread_mutex_lock(&g_thread_lock);
    for (int i = 0; i < PS3_MAX_THREADS; i++) {
        if (!g_threads[i].active) {
            guest_thread* gt = &g_threads[i];
            memset(gt, 0, sizeof(*gt));
            gt->id = g_next_thread_id++;
            if (g_next_thread_id == 0) g_next_thread_id = 1;
            pthread_mutex_unlock(&g_thread_lock);
            return gt;
        }
    }
    pthread_mutex_unlock(&g_thread_lock);
    return nullptr;
}

static void free_thread(uint32_t tid)
{
    pthread_mutex_lock(&g_thread_lock);
    for (int i = 0; i < PS3_MAX_THREADS; i++) {
        if (g_threads[i].id == tid) {
            memset(&g_threads[i], 0, sizeof(g_threads[i]));
            break;
        }
    }
    pthread_mutex_unlock(&g_thread_lock);
}

static guest_thread* thread_by_id(uint32_t tid)
{
    pthread_mutex_lock(&g_thread_lock);
    for (int i = 0; i < PS3_MAX_THREADS; i++) {
        if (g_threads[i].id == tid && g_threads[i].active) {
            pthread_mutex_unlock(&g_thread_lock);
            return &g_threads[i];
        }
    }
    pthread_mutex_unlock(&g_thread_lock);
    return nullptr;
}

/* ============================================================================
 * PS3 scheduler API (called from AOT code)
 * ========================================================================= */

extern "C" {

int32_t ps3_native_scheduler_init(void)
{
    if (g_scheduler_initialized) return CELL_OK;
    memset(g_threads, 0, sizeof(g_threads));
    g_next_thread_id = 1;
    g_scheduler_initialized = true;
    return CELL_OK;
}

int32_t ps3_native_thread_create(
    uint32_t* out_tid,
    uint32_t entry_opd,
    uint32_t arg,
    uint32_t stack_base,
    uint32_t stack_size,
    int32_t  priority,
    uint64_t affinity_mask,
    const char* name)
{
    (void)affinity_mask;

    guest_thread* gt = alloc_thread();
    if (!gt) {
        *out_tid = 0;
        return CELL_ENOMEM;
    }

    gt->entry = entry_opd;
    gt->arg = arg;
    gt->stack_base = stack_base;
    gt->stack_size = stack_size;
    gt->priority = priority;
    if (name) {
        strncpy(gt->name, name, sizeof(gt->name) - 1);
    }

    sem_init(&gt->ready, 0, 0);
    sem_init(&gt->done, 0, 0);

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    size_t host_stack = std::max((size_t)stack_size, (size_t)256 * 1024);
    pthread_attr_setstacksize(&attr, host_stack);

    int rc = pthread_create(&gt->host_tid, &attr, thread_entry, gt);
    pthread_attr_destroy(&attr);

    if (rc != 0) {
        sem_destroy(&gt->ready);
        sem_destroy(&gt->done);
        memset(gt, 0, sizeof(*gt));
        *out_tid = 0;
        return CELL_ENOMEM;
    }

    /* Wait for thread to be ready */
    sem_wait(&gt->ready);

    *out_tid = gt->id;
    return CELL_OK;
}

int32_t ps3_native_thread_join(uint32_t tid, int32_t* out_status)
{
    guest_thread* gt = thread_by_id(tid);
    if (!gt) return CELL_ESRCH;

    sem_wait(&gt->done);

    if (out_status) {
        *out_status = gt->exit_status.load(std::memory_order_acquire);
    }

    free_thread(tid);
    return CELL_OK;
}

int32_t ps3_native_thread_detach(uint32_t tid)
{
    guest_thread* gt = thread_by_id(tid);
    if (!gt) return CELL_ESRCH;

    /* Detach: let thread run freely, don't join */
    gt->active = 2; /* detached */
    return CELL_OK;
}

int32_t ps3_native_thread_cancel(uint32_t tid)
{
    guest_thread* gt = thread_by_id(tid);
    if (!gt) return CELL_ESRCH;

    /* Signal thread to exit */
    gt->active = 0;
    return CELL_OK;
}

int32_t ps3_native_thread_set_priority(uint32_t tid, int32_t priority)
{
    guest_thread* gt = thread_by_id(tid);
    if (!gt) return CELL_ESRCH;

    gt->priority = priority;
    /* On Linux, we could use sched_setscheduler, but for now just accept */
    return CELL_OK;
}

int32_t ps3_native_thread_get_priority(uint32_t tid, int32_t* out_priority)
{
    guest_thread* gt = thread_by_id(tid);
    if (!gt) return CELL_ESRCH;

    if (out_priority) *out_priority = gt->priority;
    return CELL_OK;
}

int32_t ps3_native_thread_set_name(uint32_t tid, const char* name)
{
    guest_thread* gt = thread_by_id(tid);
    if (!gt) return CELL_ESRCH;

    if (name) {
        strncpy(gt->name, name, sizeof(gt->name) - 1);
    }
    return CELL_OK;
}

void ps3_native_thread_yield(void)
{
    sched_yield();
}

uint32_t ps3_native_thread_self(void)
{
    /* Map pthread_self to a guest thread ID */
    pthread_t self = pthread_self();
    pthread_mutex_lock(&g_thread_lock);
    for (int i = 0; i < PS3_MAX_THREADS; i++) {
        if (g_threads[i].active && pthread_equal(g_threads[i].host_tid, self)) {
            pthread_mutex_unlock(&g_thread_lock);
            return g_threads[i].id;
        }
    }
    pthread_mutex_unlock(&g_thread_lock);
    return 0; /* Unknown thread */
}

/* ============================================================================
 * Mutex implementation (futex-based)
 * ========================================================================= */

struct native_mutex {
    std::atomic<int> value;
    int type;
    uint32_t owner;
};

int32_t ps3_native_mutex_create(void** handle, const char* name, uint32_t attr)
{
    (void)name;
    native_mutex* m = new native_mutex;
    m->value.store(0, std::memory_order_relaxed);
    m->type = attr & 3;
    m->owner = 0;
    *handle = m;
    return CELL_OK;
}

int32_t ps3_native_mutex_destroy(void* handle)
{
    if (!handle) return CELL_EFAULT;
    delete (native_mutex*)handle;
    return CELL_OK;
}

int32_t ps3_native_mutex_lock(void* handle, uint64_t timeout_ns)
{
    (void)timeout_ns;
    native_mutex* m = (native_mutex*)handle;
    if (!m) return CELL_EFAULT;

    int expected = 0;
    while (!m->value.compare_exchange_weak(expected, 1,
            std::memory_order_acquire, std::memory_order_relaxed)) {
        expected = 0;
        /* Simple spin-wait (real impl would use futex) */
        usleep(1);
    }
    m->owner = ps3_native_thread_self();
    return CELL_OK;
}

int32_t ps3_native_mutex_trylock(void* handle)
{
    native_mutex* m = (native_mutex*)handle;
    if (!m) return CELL_EFAULT;

    int expected = 0;
    if (m->value.compare_exchange_strong(expected, 1, std::memory_order_acquire)) {
        m->owner = ps3_native_thread_self();
        return CELL_OK;
    }
    return CELL_EBUSY;
}

int32_t ps3_native_mutex_unlock(void* handle)
{
    native_mutex* m = (native_mutex*)handle;
    if (!m) return CELL_EFAULT;

    m->owner = 0;
    m->value.store(0, std::memory_order_release);
    return CELL_OK;
}

/* ============================================================================
 * Condition variable implementation
 * ========================================================================= */

struct native_cond {
    /* Simple pthread-based condition variable wrapper */
    pthread_cond_t cond;
    pthread_mutex_t mutex;
    std::atomic<int> waiters;
};

int32_t ps3_native_cond_create(void** handle)
{
    native_cond* c = new native_cond;
    pthread_cond_init(&c->cond, nullptr);
    pthread_mutex_init(&c->mutex, nullptr);
    c->waiters.store(0, std::memory_order_relaxed);
    *handle = c;
    return CELL_OK;
}

int32_t ps3_native_cond_destroy(void* handle)
{
    if (!handle) return CELL_EFAULT;
    native_cond* c = (native_cond*)handle;
    pthread_cond_destroy(&c->cond);
    pthread_mutex_destroy(&c->mutex);
    delete c;
    return CELL_OK;
}

int32_t ps3_native_cond_signal(void* handle)
{
    native_cond* c = (native_cond*)handle;
    if (!c) return CELL_EFAULT;
    pthread_cond_signal(&c->cond);
    return CELL_OK;
}

int32_t ps3_native_cond_broadcast(void* handle)
{
    native_cond* c = (native_cond*)handle;
    if (!c) return CELL_EFAULT;
    pthread_cond_broadcast(&c->cond);
    return CELL_OK;
}

int32_t ps3_native_cond_wait(void* handle, void* mutex, uint64_t timeout_ns)
{
    (void)timeout_ns;
    native_cond* c = (native_cond*)handle;
    if (!c || !mutex) return CELL_EFAULT;
    c->waiters.fetch_add(1, std::memory_order_relaxed);
    pthread_cond_wait(&c->cond, &c->mutex);
    c->waiters.fetch_sub(1, std::memory_order_relaxed);
    return CELL_OK;
}

/* ============================================================================
 * RW Lock implementation
 * ========================================================================= */

struct native_rwlock {
    pthread_rwlock_t rwlock;
};

int32_t ps3_native_rwlock_create(void** handle)
{
    native_rwlock* rw = new native_rwlock;
    pthread_rwlock_init(&rw->rwlock, nullptr);
    *handle = rw;
    return CELL_OK;
}

int32_t ps3_native_rwlock_destroy(void* handle)
{
    if (!handle) return CELL_EFAULT;
    native_rwlock* rw = (native_rwlock*)handle;
    pthread_rwlock_destroy(&rw->rwlock);
    delete rw;
    return CELL_OK;
}

int32_t ps3_native_rwlock_rdlock(void* handle)
{
    native_rwlock* rw = (native_rwlock*)handle;
    if (!rw) return CELL_EFAULT;
    return pthread_rwlock_rdlock(&rw->rwlock) == 0 ? CELL_OK : CELL_EBUSY;
}

int32_t ps3_native_rwlock_wrlock(void* handle)
{
    native_rwlock* rw = (native_rwlock*)handle;
    if (!rw) return CELL_EFAULT;
    return pthread_rwlock_wrlock(&rw->rwlock) == 0 ? CELL_OK : CELL_EBUSY;
}

int32_t ps3_native_rwlock_unlock(void* handle)
{
    native_rwlock* rw = (native_rwlock*)handle;
    if (!rw) return CELL_EFAULT;
    return pthread_rwlock_unlock(&rw->rwlock) == 0 ? CELL_OK : CELL_EFAULT;
}

} /* extern "C */
