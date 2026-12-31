/* display_clock.h -- when the screen really refreshes, and the moment to show a
 * frame that leaves the most room before the next refresh.
 *
 * The limit of 60 FPS used to run on a clock of its own at 59.94 Hz. A screen at
 * 60.00 Hz slides past it once every 17 seconds, and while the two meet, a frame
 * that is a few milliseconds late misses the refresh: one picture stays for two
 * refreshes and the next is never seen. The FPS counter still says 60. */
#ifndef SONIC4_DISPLAY_CLOCK_H
#define SONIC4_DISPLAY_CLOCK_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A frame is shown this long after a refresh. */
#define DISPLAY_CLOCK_LEAD_NS 1000000ull

typedef struct {
    uint64_t base_ns, count;    /* the last refresh, smoothed, and its number */
    double   period_ns;         /* 0: not known yet */
    uint64_t seen_ns;           /* the last report, as it came */
    unsigned good, bad;
} display_clock;

/* A refresh of the screen at now_ns. Late reports and missing ones are allowed for. */
void display_clock_edge(display_clock* c, uint64_t now_ns);
/* When to show the frame after one shown at now_ns, for one frame each want_ns.
 * 0: the screen is not known, or want_ns is not a whole number of refreshes. */
uint64_t display_clock_next(const display_clock* c, uint64_t now_ns, uint64_t want_ns);

/* The screen of this device. Start is safe to call again; where there is no way to ask, nothing
 * is known and next gives 0. PS3RECOMP_DISPLAY_LOCK=0 turns it off. */
void display_clock_start(void);
uint64_t display_clock_slot(uint64_t now_ns, uint64_t want_ns);
/* The last refresh and its number, for measuring. */
uint64_t display_clock_last(uint64_t* count);

#ifdef __cplusplus
}
#endif
#endif
