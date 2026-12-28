/* auto_bench.c -- plays the benchmark: confirms its way through the menus until the
 * act's clock runs, then holds what the recording held at each frame of that clock.
 * Logos last seconds and loading depends on the machine, so frames counted from the
 * start of the program would put the input elsewhere on every device. */
#include "auto_bench.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

extern uint8_t* vm_base;                    /* guest memory */

typedef struct { unsigned at; uint16_t buttons; uint8_t stick[4]; } sample;
static sample* s_line;
static unsigned s_lines, s_clock_at;        /* guest address of the act's clock, in frames */
static int s_on = -1;

static void load(void)
{
    const char* path = getenv("PS3RECOMP_AUTO_BENCH");
    FILE* f = path && *path ? fopen(path, "rb") : NULL;
    char text[128];
    unsigned room = 0;
    int on = 0;
    if (path && *path && !f) fprintf(stderr, "[auto] cannot read the benchmark %s\n", path);
    while (f && fgets(text, sizeof text, f)) {
        unsigned at, b, x, y, xr, yr;
        if (sscanf(text, "clock %x", &at) == 1) { s_clock_at = at; continue; }
        if (sscanf(text, "%u %x %u %u %u %u", &at, &b, &x, &y, &xr, &yr) != 6) continue;
        if (s_lines == room) {
            sample* more = realloc(s_line, (room = room ? room * 2 : 512) * sizeof *more);
            if (!more) break;
            s_line = more;
        }
        s_line[s_lines++] = (sample){ at, (uint16_t)b, { (uint8_t)x, (uint8_t)y, (uint8_t)xr, (uint8_t)yr } };
    }
    if (f) fclose(f);
    on = s_lines && s_clock_at;
    if (on) fprintf(stderr, "[auto] benchmark of %u frames\n", s_line[s_lines - 1].at);
    __atomic_store_n(&s_on, on, __ATOMIC_RELEASE);
}

unsigned auto_bench_frames(void)
{
    if (__atomic_load_n(&s_on, __ATOMIC_ACQUIRE) < 0) load();
    return s_on > 0 ? s_line[s_lines - 1].at : 0;
}

unsigned auto_bench_clock(void)
{
    if (!vm_base || !s_clock_at) return 0;
    const uint8_t* p = vm_base + s_clock_at;
    return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3];
}

int auto_bench_pad(unsigned step, uint16_t* buttons, uint8_t stick[4])
{
    if (__atomic_load_n(&s_on, __ATOMIC_ACQUIRE) <= 0) return 0;
    const unsigned clock = auto_bench_clock();
    *buttons = 0;
    stick[0] = stick[1] = stick[2] = stick[3] = 128;
    if (!clock) {                           /* CROSS, and now and then START, which skips scenes */
        if (step % 40u < 8u) *buttons = step / 40u % 4u == 3u ? 0x0008 : 0x4000;
        return 1;
    }
    unsigned lo = 0, hi = s_lines;          /* the last line that has begun */
    while (lo < hi) {
        const unsigned mid = (lo + hi) / 2;
        if (s_line[mid].at <= clock) lo = mid + 1; else hi = mid;
    }
    if (lo) {
        *buttons = s_line[lo - 1].buttons;
        for (int i = 0; i < 4; i++) stick[i] = s_line[lo - 1].stick[i];
    }
    return 1;
}
