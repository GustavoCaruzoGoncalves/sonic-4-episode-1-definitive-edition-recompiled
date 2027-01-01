/* The screen's clock: finds the rate, survives late and missing reports, and keeps one frame per refresh. */
#include "display_clock.h"
#include <stdio.h>
#include <stdlib.h>

static int s_failed;
#define CHECK(ok, ...) do { if (!(ok)) { s_failed = 1; printf("FAIL " __VA_ARGS__); putchar('\n'); } } while (0)

static double late(void) { return (double)(rand() % 1000) / 1000; }

/* Shows frames for a minute on a screen of hz; each frame may be up to slow_ms late. Refreshes that got no new frame. */
static unsigned repeats(double hz, int lock, double slow_ms, double gpu_ms)
{
    display_clock c = {0};
    const double period = 1e9 / hz, own = 1e9 * 1001 / 60000;
    double edge = 1e9, slot = 1.2e9;
    long shown = -1;
    unsigned missed = 0;
    for (int frame = 0; frame < 3600; frame++) {
        while (edge < slot) { if (rand() % 50) display_clock_edge(&c, (uint64_t)(edge + late() * 3e5)); edge += period; }
        const double now = slot + (frame % 7 == 0 ? late() * slow_ms * 1e6 : late() * 2e5);
        const long at = (long)((now + gpu_ms * 1e6 - 1e9) / period);
        if (frame > 60 && at > shown + 1) missed += (unsigned)(at - shown - 1);
        shown = at;
        const uint64_t next = lock ? display_clock_next(&c, (uint64_t)now, (uint64_t)own) : 0;
        slot = next ? (double)next : slot + own > now ? slot + own : now;
    }
    return missed;
}

int main(void)
{
    srand(4);
    for (int i = 0; i < 3; i++) {
        const double hz[] = { 59.94, 60.0, 60.05 };
        const unsigned before = repeats(hz[i], 0, 5, 9), after = repeats(hz[i], 1, 5, 9);
        printf("%.2f Hz: %u refreshes without a new frame, %u with the screen's clock\n", hz[i], before, after);
        CHECK(after == 0, "%.2f Hz: %u", hz[i], after);
    }
    display_clock c = {0};
    CHECK(display_clock_next(&c, 5000000, 16683333) == 0, "unknown screen");
    for (int i = 1; i < 200; i++) display_clock_edge(&c, (uint64_t)i * 8333333u);
    uint64_t a = display_clock_next(&c, 199u * 8333333ull, 16683333), b = display_clock_next(&c, a, 16683333);
    CHECK(a && b - a > 16600000 && b - a < 16700000, "120 Hz: every second refresh, %llu", (unsigned long long)(b - a));
    c = (display_clock){0};
    for (int i = 1; i < 200; i++) display_clock_edge(&c, (uint64_t)i * 11111111u);
    CHECK(display_clock_next(&c, 199u * 11111111ull, 16683333) == 0, "90 Hz has no whole number");
    uint64_t t = 199u * 11111111ull;
    for (int i = 0; i < 120; i++) display_clock_edge(&c, t += 16666667u);
    CHECK(c.period_ns > 16.6e6 && c.period_ns < 16.7e6, "change of rate: %.0f", c.period_ns);
    CHECK(display_clock_next(&c, t + 600000000ull, 16683333) == 0, "screen gone");
    puts(s_failed ? "FAILED" : "ok");
    return s_failed;
}
