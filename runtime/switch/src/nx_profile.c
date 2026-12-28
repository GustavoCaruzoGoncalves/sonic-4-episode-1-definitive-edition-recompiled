/* Sampling profiler: NX_PROFILE=<file>. Every millisecond or so one busy thread is paused,
 * its registers are read and it goes on. A sample weighs the processor time the thread took
 * since the one before, so waiting costs nothing. scripts/switch_profile.py names them. */
#include "nx_platform.h"
#include <switch.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { u32 pc, lr, us; u16 thread, flip; } sample;
#define MAX_SAMPLES 120000u
static sample*  s_samples;
static volatile unsigned s_count;
static volatile bool s_stop;
static Thread   s_thread;
extern const char _start[];
extern volatile unsigned nx_bench_flip __attribute__((weak));

unsigned nx_threads_handle(unsigned index, char* name, size_t size);     /* nx_threads.c: 0 = none */

static void run(void* arg)
{
    (void)arg;
    static u64 last[96];
    const u64 base = (u64)(uintptr_t)_start;    /* offsets as in the crash report */
    const char* from = getenv("NX_PROFILE_FROM");           /* first frame of interest: the room for samples is limited */
    const unsigned start = from ? (unsigned)atoi(from) : 0;
    while (!s_stop && (&nx_bench_flip ? nx_bench_flip : 0) < start) svcSleepThread(50000000);
    while (!s_stop && s_count < MAX_SAMPLES) {
        for (unsigned i = 0; i < 96 && !s_stop; ++i) {
            const Handle h = nx_threads_handle(i, NULL, 0);
            u64 ticks = 0;
            if (!h || R_FAILED(svcGetInfo(&ticks, InfoType_ThreadTickCount, h, TickCountInfo_Total))) continue;
            const u64 used = armTicksToNs(ticks - last[i]);
            const bool first = !last[i];
            last[i] = ticks;
            if (first || used < 20000 || used > 1000000000ull) continue;
            ThreadContext c;
            if (R_FAILED(svcSetThreadActivity(h, ThreadActivity_Paused))) continue;
            const Result rc = svcGetThreadContext3(&c, h);
            svcSetThreadActivity(h, ThreadActivity_Runnable);
            if (R_FAILED(rc) || s_count >= MAX_SAMPLES) continue;
            s_samples[s_count] = (sample){ (u32)(c.pc.x - base), (u32)(c.lr - base), (u32)(used / 1000), (u16)i,
                                           (u16)(&nx_bench_flip ? nx_bench_flip : 0) };
            ++s_count;
        }
        svcSleepThread(1500000);
    }
}

/* With NX_FRAMES, which is for measuring: where every thread is once no picture was shown for
 * 45 ms, for the first few times after NX_STALL_FROM (a step of the game; 2000). */
volatile u64 nx_shown_at;
void nx_threads_dump(void);
static Thread s_watch;
static volatile bool s_watching;
static void watch(void* arg)
{
    (void)arg;
    const char* from = getenv("NX_STALL_FROM");
    const unsigned start = from ? (unsigned)atoi(from) : 2000;
    u64 seen = 0;
    for (unsigned left = 12; left && s_watching;) {
        svcSleepThread(5000000);
        const u64 at = nx_shown_at, now = armTicksToNs(armGetSystemTick());
        if (!at || at == seen || now < at + 45000000ull || !&nx_bench_flip || nx_bench_flip < start) continue;
        seen = at; --left;
        fprintf(stderr, "[stall] step %u: no picture for %llu ms\n", nx_bench_flip, (unsigned long long)(now - at) / 1000000);
        nx_threads_dump();
    }
}

void nx_profile_start(void)
{
    if (getenv("NX_FRAMES") && R_SUCCEEDED(threadCreate(&s_watch, watch, NULL, NULL, 0x4000, 0x2A, 2))) { s_watching = true; threadStart(&s_watch); }
    if (!getenv("NX_PROFILE") || !(s_samples = malloc(MAX_SAMPLES * sizeof *s_samples))) return;
    const bool ok = R_SUCCEEDED(threadCreate(&s_thread, run, NULL, NULL, 0x4000, 0x2A, 2)) && R_SUCCEEDED(threadStart(&s_thread));
    fprintf(stderr, "[switch] profiler: %s\n", ok ? "on" : "FAILED");
    if (!ok) { free(s_samples); s_samples = NULL; }
}

void nx_profile_save(void)
{
    if (s_watching) { s_watching = false; threadWaitForExit(&s_watch); }
    if (!s_samples || s_stop) return;
    s_stop = true;
    threadWaitForExit(&s_thread);
    FILE* f = fopen(getenv("NX_PROFILE"), "w");
    if (!f) return;
    char name[32];
    for (unsigned i = 0; i < 96; ++i) if (nx_threads_handle(i, name, sizeof name)) fprintf(f, "T %u %s\n", i, name);
    for (unsigned i = 0; i < s_count; ++i)
        fprintf(f, "%u %u %u %X %X\n", s_samples[i].flip, s_samples[i].thread, s_samples[i].us, s_samples[i].pc, s_samples[i].lr);
    fclose(f);
}
