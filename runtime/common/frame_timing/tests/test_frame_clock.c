/* The simulation clock against the situations that used to change the speed. */
#include "frame_clock.h"

#include <stdio.h>

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

#define P FRAME_CLOCK_BASE_NS
#define SEC 1000000000ull

/* Runs steps of `cost` ns for `seconds`, with a swap every `swap` ns when it is
 * not 0. Returns the steps done. */
static uint64_t simulate(frame_clock* c, uint64_t cost, uint64_t swap, uint64_t present, unsigned seconds)
{
    const uint64_t start = 7 * SEC, end = start + seconds * SEC;
    uint64_t now = start, seen = 0, steps = 0;
    while (now < end) {
        uint64_t wait = frame_clock_advance(c, now, P);
        if (swap) {
            const uint64_t last = start + (now - start) / swap * swap;
            if (wait && last != seen) {
                seen = last;
                frame_clock_align(c, last, P, present);
                wait = c->next_ns > now ? c->next_ns - now : 0;
            }
        }
        now += wait + cost;
        steps++;
    }
    return steps;
}

static int near(uint64_t steps, unsigned seconds)
{
    const double want = seconds * 60000.0 / 1001.0;
    return steps > want - 3 && steps < want + 3;
}

int main(void)
{
    static const unsigned rates[] = { 20, 30, 45, 60, 90, 120, 144, 240 };
    for (unsigned i = 0; i < sizeof rates / sizeof *rates; i++) {
        /* The rate of the swaps does not change the number of steps. */
        frame_clock c = {0};
        const unsigned limit = rates[i] < 60 ? 60 : rates[i];
        const uint64_t steps = simulate(&c, 4000000, frame_clock_present_ns(rates[i]),
                                        frame_clock_present_ns(limit), 60);
        if (!near(steps, 60)) printf("rate %u: %llu steps\n", rates[i], (unsigned long long)steps);
        CHECK(near(steps, 60));
        CHECK(c.dropped == 0 && c.stalls == 0);
    }
    {   /* Ticks settle just before the swap. */
        frame_clock c = {0};
        simulate(&c, 4000000, P, P, 10);
        const uint64_t phase = (c.next_ns - 7 * SEC) % P;
        const int64_t off = (int64_t)phase - (int64_t)(P - FRAME_CLOCK_LEAD_NS);
        CHECK(off > -300000 && off < 300000);
    }
    {   /* A 50 ms hitch is recovered in full, step by step. */
        frame_clock c = {0};
        uint64_t now = SEC;
        now += frame_clock_advance(&c, now, P);
        const uint64_t before = c.next_ns;
        now += 50000000;
        unsigned burst = 0;
        while (frame_clock_advance(&c, now, P) == 0) burst++;
        CHECK(burst == 2 || burst == 3);
        CHECK(c.dropped == 0 && c.next_ns == before + (burst + 1) * P);
    }
    {   /* 200 ms: the excess is counted, never silent. */
        frame_clock c = {0};
        uint64_t now = SEC;
        now += frame_clock_advance(&c, now, P);
        now += 200000000;
        unsigned burst = 0;
        while (frame_clock_advance(&c, now, P) == 0) burst++;
        CHECK(burst == FRAME_CLOCK_MAX_LATE + 1);
        CHECK(burst + c.dropped == 200000000 / P);
    }
    {   /* Loading: carry on from now, without a burst. */
        frame_clock c = {0};
        uint64_t now = SEC;
        now += frame_clock_advance(&c, now, P);
        now += 3 * SEC;
        CHECK(frame_clock_advance(&c, now, P) == 0);
        CHECK(frame_clock_advance(&c, now, P) == P);
        CHECK(c.stalls == 1 && c.dropped == 0);
    }
    {   /* Steps slower than real time: bounded backlog, every loss counted. */
        frame_clock c = {0};
        const uint64_t steps = simulate(&c, 25000000, 0, 0, 20);
        CHECK(steps >= 799 && steps <= 801);
        CHECK(near(steps + c.dropped + FRAME_CLOCK_MAX_LATE, 20));
    }
    CHECK(frame_clock_parse_fps(NULL) == 60 && frame_clock_parse_fps("") == 60);
    CHECK(frame_clock_parse_fps("-5") == 60 && frame_clock_parse_fps("abc") == 60);
    CHECK(frame_clock_parse_fps("144") == 144 && frame_clock_parse_fps("75") == 75);
    CHECK(frame_clock_parse_fps("5") == 30 && frame_clock_parse_fps("9999") == 1000);
    CHECK(frame_clock_parse_fps("0") == FRAME_CLOCK_UNLIMITED);
    CHECK(frame_clock_present_ns(FRAME_CLOCK_UNLIMITED) == 0);
    CHECK(frame_clock_cap_fps(144, 0) == 144 && frame_clock_cap_fps(FRAME_CLOCK_UNLIMITED, 0) == 0);
    CHECK(frame_clock_cap_fps(144, 90) == 90 && frame_clock_cap_fps(FRAME_CLOCK_UNLIMITED, 120) == 120);
    CHECK(frame_clock_cap_fps(60, 120) == 60);
    {   /* Present edges: right count, and a late one is not repeated. */
        uint64_t next = 0; unsigned n = 0;
        for (uint64_t t = SEC; t < 2 * SEC; t += 100000)
            n += (unsigned)frame_clock_present_due(&next, t, frame_clock_present_ns(144));
        CHECK(n == 144);
        CHECK(frame_clock_present_due(&next, 3 * SEC, frame_clock_present_ns(144)));
        CHECK(!frame_clock_present_due(&next, 3 * SEC, frame_clock_present_ns(144)));
    }
    {   /* A limit that is kept, or nearly, stays; one that is missed gives way to 60, for longer each time. */
        const struct { unsigned limit, fps, low; } t[] = { {120, 120, 0}, {120, 112, 0}, {240, 130, 0}, {90, 88, 0}, {60, 45, 0}, {0, 70, 0},
                                                           {120, 20, 0}, {120, 61, 1}, {120, 90, 1}, {90, 70, 1}, {144, 100, 1} };
        for (unsigned i = 0; i < sizeof t / sizeof *t; ++i) {
            frame_governor g = {0};
            uint64_t now = SEC, first = 0, tries = 0;
            unsigned was = t[i].limit;
            while (now < 400 * SEC) {
                const unsigned f = frame_governor_swap(&g, now, t[i].limit);
                CHECK(f == t[i].limit || (f == 60 && t[i].low));
                if (f != was && f == 60 && !first) first = now;
                if (f != was && f != 60) tries++;
                was = f;
                now += SEC / (f == 60 && t[i].limit > 60 ? 60 : t[i].fps);
            }
            CHECK(!first == !t[i].low);
            if (first) CHECK(first < 4 * SEC && tries >= 3 && tries <= 5);
        }
        /* A heavy scene that ends: the limit comes back and the next wait is short again. */
        frame_governor g = {0};
        uint64_t now = SEC;
        while (now < 4 * SEC) { frame_governor_swap(&g, now, 120); now += SEC / 65; }
        CHECK(frame_governor_swap(&g, now, 120) == 60);
        while (now < 60 * SEC) { frame_governor_swap(&g, now, 120); now += SEC / 120; }
        CHECK(frame_governor_swap(&g, now, 120) == 120 && !g.hold_ns);
    }
    printf(failures ? "%d failure(s)\n" : "frame clock: ok\n", failures);
    return failures != 0;
}
