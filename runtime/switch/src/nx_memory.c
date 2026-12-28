/* Guest memory on Horizon.
 *
 * The runtime maps 4 GiB and lets the OS back the pages it touches. Horizon has no
 * such thing, so this file reserves the address range and backs 2 MiB blocks of it
 * from the heap: when the runtime commits them, or from the exception entry when an
 * access faults (nx_exception.s). Kernel calls do not fault, they fail, so the
 * regions the game is known to use are backed at the start.
 *
 * Blocks are mapped with svcMapProcessCodeMemory. That memory can be used for file
 * access and by the GPU, and there is no limit on the number of mappings. The code
 * memory objects used when the process handle is missing allow neither, and the
 * kernel only has about ten of them. */
#include "nx_platform.h"
#include <switch.h>
#include <errno.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>

#define BLOCK      0x200000ull
#define WINDOW     0x100200000ull          /* 4 GiB, and a block for the guard */
#define BLOCKS     (WINDOW / BLOCK)

static uint8_t* s_base;
static uint8_t  s_backed[BLOCKS];
static Mutex    s_lock;
static Handle   s_self;
static unsigned s_by_fault, s_by_commit, s_eager, s_failed;
static Result   s_last_error;

/* Call with s_lock held. */
static int back(size_t first, size_t count)
{
    const size_t size = count * BLOCK;
    void* source = memalign(BLOCK, size);
    if (!source) { s_failed++; return 0; }
    memset(source, 0, size);
    uint8_t* at = s_base + first * BLOCK;
    Result rc = MAKERESULT(Module_Libnx, LibnxError_NotFound);
    if (s_self != INVALID_HANDLE) {
        rc = svcMapProcessCodeMemory(s_self, (u64)at, (u64)source, size);
        if (R_SUCCEEDED(rc)) {
            rc = svcSetProcessMemoryPermission(s_self, (u64)at, size, Perm_Rw);
            if (R_FAILED(rc)) svcUnmapProcessCodeMemory(s_self, (u64)at, (u64)source, size);
        }
    }
    if (R_FAILED(rc)) {
        s_last_error = rc;
        Handle code;
        rc = svcCreateCodeMemory(&code, source, size);
        if (R_SUCCEEDED(rc)) {
            rc = svcControlCodeMemory(code, CodeMapOperation_MapOwner, at, size, Perm_Rw);
            if (R_FAILED(rc)) svcCloseHandle(code);
        }
    }
    if (R_FAILED(rc)) { s_last_error = rc; s_failed++; free(source); return 0; }
    memset(s_backed + first, 1, count);
    return 1;
}

static int back_range(uint64_t offset, uint64_t size, unsigned* counter)
{
    if (!size) return 1;
    const size_t last = (size_t)((offset + size - 1) / BLOCK);
    int ok = 1;
    mutexLock(&s_lock);
    for (size_t i = (size_t)(offset / BLOCK); i <= last && ok;) {
        if (s_backed[i]) { ++i; continue; }
        size_t n = 1;
        while (i + n <= last && !s_backed[i + n]) ++n;
        ok = back(i, n);
        if (ok) *counter += (unsigned)n;
        i += n;
    }
    mutexUnlock(&s_lock);
    return ok;
}

static int in_window(const void* p) { return s_base && (const uint8_t*)p >= s_base && (const uint8_t*)p < s_base + WINDOW; }

int nx_guest_fault(uint64_t address)
{
    if (!in_window((void*)address)) return 0;
    const uint64_t offset = address - (uint64_t)s_base;
    /* Another thread may have backed it since: the access is then simply repeated. */
    return back_range(offset, 1, &s_by_fault);
}

static void* map_window(void)
{
    if (s_base) { errno = ENOMEM; return MAP_FAILED; }
    s_self = envGetOwnProcessHandle();
    virtmemLock();
    void* found = virtmemFindAslr(WINDOW + 0x100000000ull, 0x10000);
    uint8_t* base = (uint8_t*)(((uint64_t)found + 0xFFFFFFFFull) & ~0xFFFFFFFFull);
    VirtmemReservation* held = found ? virtmemAddReservation(base, WINDOW) : NULL;
    virtmemUnlock();
    if (!held) { errno = ENOMEM; return MAP_FAILED; }
    s_base = base;
    /* Image and low heap; main memory; RSX local memory; thread stacks. */
    static const struct { uint32_t at, size; } eager[] = {
        {0x00000000u, 0x01000000u}, {0x0E000000u, 0x02000000u}, {0x10000000u, 0x0C000000u},
        {0xC0000000u, 0x10000000u}, {0xD0000000u, 0x01000000u},
    };
    for (size_t i = 0; i < sizeof eager / sizeof *eager; ++i)
        if (!back_range(eager[i].at, eager[i].size, &s_eager)) {
            fprintf(stderr, "[switch] guest region 0x%08X was not backed: 0x%X\n", eager[i].at, s_last_error);
            errno = ENOMEM;
            return MAP_FAILED;
        }
    fprintf(stderr, "[switch] guest window at %p, %u MiB backed (%s)\n", (void*)base, s_eager * 2,
            s_self != INVALID_HANDLE && !s_last_error ? "process memory" : "code memory");
    /* Exercise the fault path once, here, where a failure is easy to read in the log. */
    fflush(stderr);
    volatile uint64_t* probe = (volatile uint64_t*)(base + 0x30000008u);
    *probe = 0x5A5A;
    fprintf(stderr, "[switch] fault path: %s\n", *probe == 0x5A5A && s_by_fault == 1 ? "ok" : "FAILED");
    if (s_last_error) fprintf(stderr, "[switch] svcMapProcessCodeMemory: 0x%X\n", s_last_error);
    return base;
}

void nx_memory_report(void)
{
    u64 used = 0, total = 0;
    svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    const struct mallinfo m = mallinfo();
    fprintf(stderr, "[switch-mem] guest_mib=%u by_fault_mib=%u by_commit_mib=%u failed=%u heap_used_mib=%zu process_mib=%llu/%llu\n",
            (s_eager + s_by_fault + s_by_commit) * 2, s_by_fault * 2, s_by_commit * 2, s_failed,
            (size_t)m.uordblks >> 20, (unsigned long long)(used >> 20), (unsigned long long)(total >> 20));
}

void* mmap(void* at, size_t size, int prot, int flags, int fd, off_t offset)
{
    (void)prot; (void)offset;
    if (fd != -1 || !(flags & MAP_ANONYMOUS) || !size) { errno = ENODEV; return MAP_FAILED; }
    if (size >= 0x100000000ull) return map_window();
    if (at) { errno = EINVAL; return MAP_FAILED; }
    size = (size + 0xFFF) & ~(size_t)0xFFF;
    void* p = memalign(0x1000, size);
    if (!p) { errno = ENOMEM; return MAP_FAILED; }
    memset(p, 0, size);
    return p;
}

int munmap(void* at, size_t size)
{
    (void)size;
    if (!in_window(at)) free(at);          /* the guest window lives as long as the process */
    return 0;
}

/* Protection is not enforced: the runtime uses it for diagnostics (stack guards, the
 * compressed-tile trap) and to commit pages, which is the part that matters here. */
int mprotect(void* at, size_t size, int prot)
{
    if (!in_window(at) || !(prot & PROT_WRITE)) return 0;
    /* guest_arena_map opens the whole window at once: that is a reservation, not a commit.
     * Pages come later, from a real commit or from the exception entry. */
    if (size >= 0x100000000ull) return 0;
    if (back_range((uint64_t)at - (uint64_t)s_base, size, &s_by_commit)) return 0;
    errno = ENOMEM;
    return -1;
}

int madvise(void* at, size_t size, int advice)
{
    if (advice == MADV_DONTNEED && in_window(at)) {
        const uint64_t from = (uint64_t)at - (uint64_t)s_base;
        for (uint64_t o = from; o < from + size;) {
            uint64_t next = (o / BLOCK + 1) * BLOCK;
            if (next > from + size) next = from + size;
            if (s_backed[o / BLOCK]) memset(s_base + o, 0, next - o);
            o = next;
        }
    }
    return 0;
}
