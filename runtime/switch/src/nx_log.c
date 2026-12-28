/* stdout and stderr go to a memory ring; a thread writes it to the SD card twice a
 * second. A line written straight to the card costs milliseconds, and the runtime
 * writes from the threads that are being measured. */
#include "nx_platform.h"
#include <switch.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/iosupport.h>
#include <unistd.h>

#define RING (4u << 20)
static char     s_ring[RING];
static uint64_t s_head, s_tail;           /* bytes ever written, bytes ever saved */
static uint64_t s_lost;
static Mutex    s_lock, s_file_lock;
static int      s_file = -1;
static Thread   s_thread;
static bool     s_run;

static ssize_t ring_write(struct _reent* r, void* fd, const char* text, size_t size)
{
    (void)r; (void)fd;
    mutexLock(&s_lock);
    size_t n = size;
    if (n > RING - (size_t)(s_head - s_tail)) { n = RING - (size_t)(s_head - s_tail); s_lost += size - n; }
    const size_t at = (size_t)(s_head % RING), first = n < RING - at ? n : RING - at;
    memcpy(s_ring + at, text, first);
    memcpy(s_ring, text + first, n - first);
    s_head += n;
    mutexUnlock(&s_lock);
    return (ssize_t)size;
}

static void save(void)
{
    if (s_file < 0) return;
    mutexLock(&s_file_lock);
    for (;;) {
        mutexLock(&s_lock);
        const uint64_t tail = s_tail;
        const size_t at = (size_t)(tail % RING);
        size_t n = (size_t)(s_head - tail);
        mutexUnlock(&s_lock);
        if (n > RING - at) n = RING - at;
        if (n > 0x40000) n = 0x40000;
        if (!n) break;
        if (write(s_file, s_ring + at, n) != (ssize_t)n) break;
        mutexLock(&s_lock); s_tail = tail + n; mutexUnlock(&s_lock);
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
    for (size_t i = 0; i < n;) {
        const size_t at = (size_t)((*cursor + i) % RING);
        const size_t part = n - i < RING - at ? n - i : RING - at;
        memcpy(out + i, s_ring + at, part);
        i += part;
    }
    *cursor += n;
    mutexUnlock(&s_lock);
    return n;
}

void nx_log_flush(void) { fflush(stdout); fflush(stderr); save(); }

/* The crashed thread may hold either lock, so nobody is waited for for long. */
void nx_log_crash(const char* text, size_t size)
{
    for (int i = 0; i < 200 && !mutexTryLock(&s_lock); ++i) svcSleepThread(1000000);
    mutexUnlock(&s_lock);
    ring_write(NULL, NULL, text, size);
    save();
}

static void saver(void* arg)
{
    (void)arg;
    while (__atomic_load_n(&s_run, __ATOMIC_ACQUIRE)) { svcSleepThread(500000000); save(); }
}

int nx_log_open(const char* path)
{
    static const devoptab_t device = { .name = "log", .structSize = sizeof(int), .write_r = ring_write };
    s_file = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (s_file < 0) return 0;
    devoptab_list[STD_OUT] = &device;
    devoptab_list[STD_ERR] = &device;
    setvbuf(stdout, NULL, _IOLBF, 1024);
    setvbuf(stderr, NULL, _IOLBF, 1024);
    s_run = true;
    if (R_SUCCEEDED(threadCreate(&s_thread, saver, NULL, NULL, 0x8000, 0x3B, 0))) threadStart(&s_thread);
    return 1;
}
