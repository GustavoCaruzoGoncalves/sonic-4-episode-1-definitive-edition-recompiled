/* Log and threads for runtime/switch's nx_posix.c and nx_crash.c, in a form that can end:
 * the launcher gives its memory back when it opens the game. */
#include "nxl_glue.h"
#include "nxl_host.h"
#include <switch.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/iosupport.h>
#include <unistd.h>

#define RING (512u << 10)
static char     s_ring[RING];
static uint64_t s_head, s_tail;                      /* bytes ever written, bytes ever saved */
static Mutex    s_lock, s_file_lock;
static int      s_file = -1;
static Thread   s_thread;
static volatile int s_run;
static const devoptab_t* s_was[2];

static ssize_t ring_write(struct _reent* r, void* fd, const char* text, size_t size)
{
    (void)r; (void)fd;
    mutexLock(&s_lock);
    for (size_t i = 0; i < size; ++i) s_ring[(s_head + i) % RING] = text[i];
    s_head += size;
    if (s_head - s_tail > RING) s_tail = s_head - RING;
    mutexUnlock(&s_lock);
    return (ssize_t)size;
}
static void save(void)
{
    static char block[0x4000];
    if (s_file < 0) return;
    mutexLock(&s_file_lock);
    for (;;) {
        mutexLock(&s_lock);
        size_t n = (size_t)(s_head - s_tail);
        if (n > sizeof block) n = sizeof block;
        for (size_t i = 0; i < n; ++i) block[i] = s_ring[(s_tail + i) % RING];
        s_tail += n;
        mutexUnlock(&s_lock);
        if (!n || write(s_file, block, n) != (ssize_t)n) break;
    }
    fsync(s_file);
    mutexUnlock(&s_file_lock);
}
size_t nx_log_read(uint64_t* cursor, char* out, size_t size)
{
    mutexLock(&s_lock);
    const uint64_t oldest = s_head > RING ? s_head - RING : 0;
    if (*cursor < oldest || *cursor > s_head) *cursor = oldest;
    size_t n = (size_t)(s_head - *cursor);
    if (n > size) n = size;
    for (size_t i = 0; i < n; ++i) out[i] = s_ring[(*cursor + i) % RING];
    *cursor += n;
    mutexUnlock(&s_lock);
    return n;
}
void nx_log_flush(void) { fflush(stdout); fflush(stderr); save(); }
void nx_log_crash(const char* text, size_t size)
{
    /* The thread that crashed may hold the lock. */
    for (int i = 0; i < 200 && !mutexTryLock(&s_lock); ++i) svcSleepThread(1000000);
    mutexUnlock(&s_lock);
    ring_write(NULL, NULL, text, size);
    save();
}
static void saver(void* arg)
{
    (void)arg;
    for (int n = 0; s_run; ++n) { svcSleepThread(100000000); if (n % 5 == 0) save(); }
}
int nx_log_open(const char* path)
{
    static const devoptab_t device = { .name = "log", .structSize = sizeof(int), .write_r = ring_write };
    s_file = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    s_was[0] = devoptab_list[STD_OUT]; s_was[1] = devoptab_list[STD_ERR];
    devoptab_list[STD_OUT] = devoptab_list[STD_ERR] = &device;
    setvbuf(stdout, NULL, _IOLBF, 1024);
    setvbuf(stderr, NULL, _IOLBF, 1024);
    s_run = 1;
    if (R_FAILED(threadCreate(&s_thread, saver, NULL, NULL, 0x8000, 0x3B, 0)) || R_FAILED(threadStart(&s_thread))) s_run = 0;
    return s_file >= 0;
}
void nx_log_close(void)
{
    if (s_run) { s_run = 0; threadWaitForExit(&s_thread); threadClose(&s_thread); }
    nx_log_flush();
    devoptab_list[STD_OUT] = s_was[0]; devoptab_list[STD_ERR] = s_was[1];
    if (s_file >= 0) close(s_file);
    s_file = -1;
}

/* What the game's crash and exit code asks for and the launcher does not have. */
int  nx_guest_fault(uint64_t address) { (void)address; return 0; }
void nx_memory_report(void) {}
void nx_profile_save(void) {}
void nx_dock_clocks_end(void) {}                     /* the launcher never touches the clocks */

/* ---- threads -------------------------------------------------------------------------
 * Rust reads the thread pointer from TPIDR_EL0; libnx leaves that register alone. */
void nx_thread_pointer(void) { __asm__ volatile("msr tpidr_el0, %0" :: "r"(__builtin_thread_pointer())); }
static int s_alive;
int nxl_threads_all(void) { return __atomic_load_n(&s_alive, __ATOMIC_ACQUIRE); }
struct start { void* (*fn)(void*); void* arg; };
static void* begin(void* p)
{
    const struct start s = *(struct start*)p;
    free(p);
    nx_thread_pointer();
    void* result = s.fn(s.arg);
    __atomic_sub_fetch(&s_alive, 1, __ATOMIC_ACQ_REL);
    return result;
}
int __real_pthread_create(pthread_t*, const pthread_attr_t*, void* (*)(void*), void*);
int __wrap_pthread_create(pthread_t* t, const pthread_attr_t* a, void* (*fn)(void*), void* arg)
{
    pthread_attr_t local;
    struct start* s = malloc(sizeof *s);
    if (!s) return ENOMEM;
    s->fn = fn; s->arg = arg;
    if (!a) { pthread_attr_init(&local); pthread_attr_setstacksize(&local, 512u << 10); }
    __atomic_add_fetch(&s_alive, 1, __ATOMIC_ACQ_REL);
    const int rc = __real_pthread_create(t, a ? a : &local, begin, s);
    if (rc) { __atomic_sub_fetch(&s_alive, 1, __ATOMIC_ACQ_REL); free(s); }
    if (!a) pthread_attr_destroy(&local);
    return rc;
}
