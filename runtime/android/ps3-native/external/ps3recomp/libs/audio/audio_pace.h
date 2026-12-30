/*
 * ps3recomp - cellAudio mixer pacing decision (pure, host-independent)
 *
 * The PS3 mixes one block of 256 samples at 48 kHz per period on a fixed clock:
 * 16,000,000 / 3 ns (5.333 ms), 187.5 blocks per second, one guest event each.
 * The mixer keeps that cadence on the host's monotonic clock and uses the host
 * device's queue only as a guard against the drift between the device's clock
 * and the host's. Pacing on the queue alone paces on the device's pulls, and a
 * device that pulls two blocks at once (macOS SDL) then turns the guest's
 * steady events into pairs 10.7 ms apart.
 */

#ifndef PS3RECOMP_AUDIO_PACE_H
#define PS3RECOMP_AUDIO_PACE_H

#include <stdbool.h>
#include <stdint.h>

/* Deadline n is anchor + n * NUM / DENOM: computed from n, so 1e6 periods carry
 * no rounding drift (a fixed 5,333,333 ns step loses 1/3 ns per period). */
#define AUDIO_PACE_PERIOD_NUM_NS    16000000ULL
#define AUDIO_PACE_PERIOD_DENOM     3ULL

/* At a deadline with this many blocks queued, skip the period: the device's
 * clock runs slower than the host's. Six blocks bound the added latency at 32 ms. */
#define AUDIO_PACE_QUEUE_HI_BLOCKS  6U

/* Before a deadline with fewer blocks queued, mix now and restart the cadence:
 * the device's clock runs faster than the host's, or it just started. Two blocks
 * cover a device that pulls two at a time. */
#define AUDIO_PACE_QUEUE_LO_BLOCKS  2U

/* More than this many periods late (a host stall, a debugger stop), restart the
 * cadence at now instead of mixing the backlog as a burst of guest events. */
#define AUDIO_PACE_STALL_PERIODS    4U

typedef enum audio_pace_action {
    AUDIO_PACE_ACTION_MIX,   /* mix one block now */
    AUDIO_PACE_ACTION_SLEEP, /* sleep until deadline_ns, then decide again */
    AUDIO_PACE_ACTION_SKIP,  /* no block this period (queue at HI) */
} audio_pace_action;

typedef struct audio_pace_state {
    uint64_t anchor_ns;
    uint64_t period_idx;
    uint64_t reanchor_count;
} audio_pace_state;

typedef struct audio_pace_decision {
    audio_pace_action action;
    uint64_t deadline_ns;   /* when action == SLEEP */
    uint64_t sleep_ns;      /* deadline_ns - now_ns when action == SLEEP */
    bool reanchored;        /* the cadence restarted at now during this call */
} audio_pace_decision;

static inline uint64_t audio_pace_deadline(const audio_pace_state* state)
{
    return state->anchor_ns + (state->period_idx * AUDIO_PACE_PERIOD_NUM_NS) / AUDIO_PACE_PERIOD_DENOM;
}

static inline void audio_pace_init(audio_pace_state* state, uint64_t now_ns)
{
    state->anchor_ns = now_ns;
    state->period_idx = 0;
    state->reanchor_count = 0;
}

static inline audio_pace_decision audio_pace_decide(audio_pace_state* state, uint64_t now_ns,
                                                    uint32_t queued_blocks, bool has_device)
{
    audio_pace_decision dec;
    dec.action = AUDIO_PACE_ACTION_MIX;
    dec.deadline_ns = 0;
    dec.sleep_ns = 0;
    dec.reanchored = false;

    uint64_t deadline = audio_pace_deadline(state);
    const uint64_t stall_ns = (AUDIO_PACE_STALL_PERIODS * AUDIO_PACE_PERIOD_NUM_NS) / AUDIO_PACE_PERIOD_DENOM;

    if (now_ns > deadline && now_ns - deadline > stall_ns) {
        state->anchor_ns = now_ns;
        state->period_idx = 0;
        state->reanchor_count++;
        dec.reanchored = true;
        deadline = now_ns;
    }

    if (has_device && now_ns < deadline && queued_blocks < AUDIO_PACE_QUEUE_LO_BLOCKS) {
        if (state->anchor_ns != now_ns) {
            state->anchor_ns = now_ns;
            state->reanchor_count++;
            dec.reanchored = true;
        }
        state->period_idx = 1;
        return dec;
    }

    if (now_ns < deadline) {
        dec.action = AUDIO_PACE_ACTION_SLEEP;
        dec.deadline_ns = deadline;
        dec.sleep_ns = deadline - now_ns;
        return dec;
    }

    state->period_idx++;
    if (has_device && queued_blocks >= AUDIO_PACE_QUEUE_HI_BLOCKS)
        dec.action = AUDIO_PACE_ACTION_SKIP;
    return dec;
}

/* ---------------------------------------------------------------------------
 * Devices that pull in bursts (Android)
 *
 * The Android mixer empties about four blocks of the track at a time, so the
 * queue level swings by that much every ~21 ms. Judging it at one instant, as
 * LO and HI do, restarts the cadence at every trough and hands the guest its
 * events in bunches it cannot answer in time. Here the lowest level seen over
 * a window decides, and the cadence is bent by 1/16 of a period at a time:
 * the guest never gets two events together and no block is dropped.
 * -----------------------------------------------------------------------*/
#define AUDIO_PACE_WINDOW_PERIODS   64U
#define AUDIO_PACE_TRIM_STEPS       16U
#define AUDIO_PACE_TROUGH_LO        2U
#define AUDIO_PACE_TROUGH_HI        4U
/* Silence queued when the device has run dry: one gap, then a full cushion,
 * instead of a gap at every pull. */
#define AUDIO_PACE_REFILL_BLOCKS    5U

/* Cushion for PS3_AUDIO_BUF_MS, the range the WASAPI backend accepts (10..500):
 * that many milliseconds of blocks, but never below the default cushion above:
 * a pull takes about four blocks at once, so less cannot stay ahead of it.
 * Absent or out of range keeps the default. */
static inline uint32_t audio_pace_cushion_blocks(int buf_ms)
{
    if (buf_ms < 10 || buf_ms > 500) return AUDIO_PACE_REFILL_BLOCKS;
    /* blocks * 16,000,000 / 3 ns <= buf_ms * 1e6 ns  <=>  blocks <= buf_ms * 3 / 16 */
    const uint32_t blocks = (uint32_t)buf_ms * 3u / 16u;
    return blocks < AUDIO_PACE_REFILL_BLOCKS ? AUDIO_PACE_REFILL_BLOCKS : blocks;
}

typedef struct audio_pace_trough {
    uint32_t lowest, seen, trim_left;
    int trim;               /* -1 earlier, +1 later */
    uint32_t lo, hi;        /* band for `lowest`; the defaults at the default cushion */
} audio_pace_trough;

static inline void audio_pace_trough_init(audio_pace_trough* t)
{
    t->lowest = UINT32_MAX; t->seen = 0; t->trim_left = 0; t->trim = 0;
    t->lo = AUDIO_PACE_TROUGH_LO; t->hi = AUDIO_PACE_TROUGH_HI;
}

/* The band of a cushion: its lowest level stays about one pull (and the
 * default margin) below the refill level, so a larger cushion is not trimmed
 * back down to the default one within seconds. */
static inline void audio_pace_trough_init_cushion(audio_pace_trough* t, uint32_t cushion_blocks)
{
    audio_pace_trough_init(t);
    if (cushion_blocks > 6u) {
        t->lo = cushion_blocks - 6u;
        if (t->lo < AUDIO_PACE_TROUGH_LO) t->lo = AUDIO_PACE_TROUGH_LO;
        t->hi = t->lo + (AUDIO_PACE_TROUGH_HI - AUDIO_PACE_TROUGH_LO);
    }
}

/* Once per block, with the level found before it is queued. */
static inline void audio_pace_trough_note(audio_pace_trough* t, audio_pace_state* state, uint32_t queued_blocks)
{
    if (queued_blocks < t->lowest) t->lowest = queued_blocks;
    if (t->trim_left) {
        const uint64_t step = AUDIO_PACE_PERIOD_NUM_NS / AUDIO_PACE_PERIOD_DENOM / AUDIO_PACE_TRIM_STEPS;
        state->anchor_ns = t->trim < 0 ? state->anchor_ns - step : state->anchor_ns + step;
        t->trim_left--;
    }
    if (++t->seen < AUDIO_PACE_WINDOW_PERIODS) return;
    t->trim = t->lowest < t->lo ? -1 : t->lowest > t->hi ? 1 : 0;
    t->trim_left = t->trim ? AUDIO_PACE_TRIM_STEPS : 0;
    t->seen = 0; t->lowest = UINT32_MAX;
}

/* The device stopped pulling while blocks went on being queued: Android pauses
 * it with the app in the background. What piled up would be heard as delay for
 * as long as the game runs, so at this level the queue is emptied instead. It is
 * far above what the pulls and the trough reach, and leaves at most 85 ms over
 * the cushion for the trough to take back. */
#define AUDIO_PACE_STALE_BLOCKS     16U
static inline bool audio_pace_queue_stale(uint32_t queued_blocks, uint32_t cushion_blocks)
{
    return queued_blocks >= cushion_blocks + AUDIO_PACE_STALE_BLOCKS;
}

#endif /* PS3RECOMP_AUDIO_PACE_H */
