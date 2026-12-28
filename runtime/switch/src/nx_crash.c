/* What happens with an exception: back the guest page, or report and end. */
#include "nx_platform.h"
#include <switch.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

extern const char _start[];

static struct {
    unsigned kind;
    uint64_t x[29], fp, lr, sp, pc, far;
    uint32_t esr;
} s_crash;
static uint8_t s_crash_stack[0x8000] __attribute__((aligned(16)));

static void line(const char* format, ...) __attribute__((format(printf, 1, 2)));
static void line(const char* format, ...)
{
    char text[256];
    va_list args;
    va_start(args, format);
    const int n = vsnprintf(text, sizeof text, format, args);
    va_end(args);
    if (n > 0) nx_log_crash(text, (size_t)n < sizeof text ? (size_t)n : sizeof text - 1);
}

static int readable(uint64_t at)
{
    MemoryInfo info; u32 page;
    return !(at & 7) && R_SUCCEEDED(svcQueryMemory(&info, &page, at)) && (info.perm & Perm_R);
}

/* Runs as ordinary code on the thread that faulted. */
static void __attribute__((noreturn)) crash_report(void)
{
    const uint64_t base = (uint64_t)_start;
    line("\n[switch-crash] kind=0x%X esr=0x%08X far=0x%llX image=0x%llX\n", s_crash.kind, s_crash.esr,
         (unsigned long long)s_crash.far, (unsigned long long)base);
    line("[switch-crash] pc=0x%llX (+0x%llX) lr=0x%llX (+0x%llX) sp=0x%llX\n", (unsigned long long)s_crash.pc,
         (unsigned long long)(s_crash.pc - base), (unsigned long long)s_crash.lr, (unsigned long long)(s_crash.lr - base),
         (unsigned long long)s_crash.sp);
    for (int i = 0; i < 28; i += 4)
        line("[switch-crash] x%-2d %016llX %016llX %016llX %016llX\n", i, (unsigned long long)s_crash.x[i],
             (unsigned long long)s_crash.x[i + 1], (unsigned long long)s_crash.x[i + 2], (unsigned long long)s_crash.x[i + 3]);
    uint64_t fp = s_crash.fp;
    for (int i = 0; i < 32 && fp && readable(fp) && readable(fp + 8); ++i) {
        const uint64_t* frame = (const uint64_t*)fp;
        line("[switch-crash] #%d +0x%llX\n", i, (unsigned long long)(frame[1] - base));
        if (frame[0] <= fp) break;
        fp = frame[0];
    }
    nx_exit(1);
}

void nx_exception_filter(unsigned kind, ThreadExceptionFrameA64* f, const uint64_t* high, uint64_t fp)
{
    if (kind == ThreadExceptionDesc_MisalignedPC || kind == ThreadExceptionDesc_InstructionAbort) { /* never ours */ }
    else if ((f->esr >> 26) == 0x24 && nx_guest_fault(f->far)) return;   /* data abort from EL0 */

    static bool reported;
    if (reported) {                         /* a second thread, or the report itself: stay out */
        f->elr_el1 = (u64)svcExitThread;
        return;
    }
    reported = true;
    s_crash.kind = kind; s_crash.esr = f->esr; s_crash.far = f->far;
    memcpy(s_crash.x, f->cpu_gprs, sizeof f->cpu_gprs);
    memcpy(s_crash.x + 9, high, 20 * sizeof *high);
    s_crash.fp = fp; s_crash.lr = f->lr; s_crash.sp = f->sp; s_crash.pc = f->elr_el1;
    f->sp = (u64)(s_crash_stack + sizeof s_crash_stack);
    f->elr_el1 = (u64)crash_report;
}
