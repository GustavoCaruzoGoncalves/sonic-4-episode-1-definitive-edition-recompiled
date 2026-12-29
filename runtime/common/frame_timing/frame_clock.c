#include "frame_clock.h"

#include <stdio.h>
#include <stdlib.h>

uint64_t frame_clock_advance(frame_clock* c, uint64_t now_ns, uint64_t period_ns)
{
    c->ticks++;
    if (!c->started) {
        c->started = 1;
        c->next_ns = now_ns + period_ns;
        return period_ns;
    }
    c->next_ns += period_ns;
    if (now_ns < c->next_ns) return c->next_ns - now_ns;

    const uint64_t late = (now_ns - c->next_ns) / period_ns;
    if (late >= FRAME_CLOCK_STALL) {
        c->stalls++;
        c->next_ns = now_ns;
    } else if (late > FRAME_CLOCK_MAX_LATE) {
        c->dropped += late - FRAME_CLOCK_MAX_LATE;
        c->next_ns += (late - FRAME_CLOCK_MAX_LATE) * period_ns;
    }
    if (late) c->late_ticks++;
    return 0;
}

void frame_clock_align(frame_clock* c, uint64_t swap_ns, uint64_t period_ns, uint64_t present_ns)
{
    if (!c->started || !present_ns) return;
    /* Whole multiple, allowing for the rounding of both periods. */
    const uint64_t rest = period_ns % present_ns;
    if (rest > 100 && present_ns - rest > 100) return;

    int64_t error = ((int64_t)(swap_ns - c->next_ns) - FRAME_CLOCK_LEAD_NS) % (int64_t)present_ns;
    if (error > (int64_t)(present_ns / 2)) error -= (int64_t)present_ns;
    if (error < -(int64_t)(present_ns / 2)) error += (int64_t)present_ns;
    if (error > FRAME_CLOCK_SLEW_NS) error = FRAME_CLOCK_SLEW_NS;
    if (error < -FRAME_CLOCK_SLEW_NS) error = -FRAME_CLOCK_SLEW_NS;
    c->next_ns += (uint64_t)error;
}

unsigned frame_clock_parse_fps(const char* text)
{
    char* end = NULL;
    const unsigned long fps = text ? strtoul(text, &end, 10) : 0;
    if (!text || end == text || *end || *text == '-') return 60;
    if (fps == 0) return FRAME_CLOCK_UNLIMITED;
    return fps < 30 ? 30u : fps > 1000 ? 1000u : (unsigned)fps;
}

unsigned frame_clock_cap_fps(unsigned fps, unsigned display_hz)
{
    if (!display_hz) return fps;
    return fps == FRAME_CLOCK_UNLIMITED || fps > display_hz ? display_hz : fps;
}

static int s_present_fps = -1;
static int s_held;      /* 60 instead of a limit that is not kept */

static unsigned store_present_fps(unsigned fps)
{
    const char* hz = getenv("PS3RECOMP_DISPLAY_HZ");
    fps = frame_clock_cap_fps(fps, hz && *hz ? frame_clock_parse_fps(hz) : 0);
    __atomic_store_n(&s_present_fps, (int)fps, __ATOMIC_RELAXED);
    return fps;
}

unsigned frame_clock_present_fps(void)
{
    const int value = __atomic_load_n(&s_present_fps, __ATOMIC_RELAXED);
    if (__atomic_load_n(&s_held, __ATOMIC_RELAXED)) return 60;
    return value >= 0 ? (unsigned)value : store_present_fps(frame_clock_parse_fps(getenv("PS3RECOMP_FPS_LIMIT")));
}

void frame_clock_set_present_fps(unsigned fps)
{
    store_present_fps(fps);
    __atomic_store_n(&s_held, 0, __ATOMIC_RELAXED);
}

unsigned frame_governor_swap(frame_governor* g, uint64_t now_ns, unsigned limit)
{
    if (limit != g->limit) *g = (frame_governor){ .limit = limit };
    if (limit <= 60u) return limit;     /* and unlimited: nothing to keep */
    if (g->until_ns) {
        if (now_ns < g->until_ns) return 60;
        g->until_ns = 0;
        g->window_ns = 0;
        g->good_ns = now_ns;
    }
    const uint64_t length = now_ns - g->window_ns;
    if (!g->window_ns || length > 1000000000ull) {      /* the first, or a pause */
        g->window_ns = now_ns;
        g->swaps = g->misses = 0;
        return limit;
    }
    g->swaps++;
    if (length < 500000000ull) return limit;
    const double fps = g->swaps * 1e9 / (double)length;
    g->window_ns = now_ns;
    g->swaps = 0;
    /* From 110 on nearly every image is shown twice and the difference is small.
     * Under 30 it is loading, or a device that 60 does not help either. */
    if (fps < 30.0 || fps >= 110.0 || fps >= 0.9 * limit) {
        g->misses = 0;
        if (g->hold_ns && now_ns - g->good_ns > FRAME_CLOCK_HOLD_NS) g->hold_ns = 0;
        return limit;
    }
    if (++g->misses < FRAME_CLOCK_MISSES) return limit;
    g->misses = 0;
    g->hold_ns = !g->hold_ns ? FRAME_CLOCK_HOLD_NS : g->hold_ns * 2 > FRAME_CLOCK_HOLD_MAX ? FRAME_CLOCK_HOLD_MAX : g->hold_ns * 2;
    g->until_ns = now_ns + g->hold_ns;
    return 60;
}

int frame_clock_held(void) { return __atomic_load_n(&s_held, __ATOMIC_RELAXED); }

void frame_clock_swapped(uint64_t now_ns)
{
    static frame_governor g;
    const int limit = __atomic_load_n(&s_present_fps, __ATOMIC_RELAXED);
    if (limit < 0) return;
    const int held = frame_governor_swap(&g, now_ns, (unsigned)limit) != (unsigned)limit;
    if (held == __atomic_exchange_n(&s_held, held, __ATOMIC_RELAXED)) return;
    if (held) fprintf(stderr, "[frame-timing] %d fps cannot be kept: 60 for %u s\n", limit, (unsigned)(g.hold_ns / 1000000000ull));
    else fprintf(stderr, "[frame-timing] trying %d fps again\n", limit);
}

uint64_t frame_clock_present_ns(unsigned fps)
{
    return fps ? 1000000000ull * 1001ull / (1000ull * fps) : 0;
}

uint64_t frame_clock_present_period(unsigned fps, int extra_ms)
{
    if (extra_ms <= 0) return fps == 60u ? 0 : frame_clock_present_ns(fps);
    return frame_clock_present_ns(fps ? fps : 60u) + (uint64_t)extra_ms * 1000000ull;
}

int frame_clock_present_due(uint64_t* next_ns, uint64_t now_ns, uint64_t present_ns)
{
    if (!*next_ns) *next_ns = now_ns;
    if (now_ns < *next_ns) return 0;
    *next_ns += ((now_ns - *next_ns) / present_ns + 1) * present_ns;
    return 1;
}
