/* guest_hooks.cpp -- the simulation clock of Sonic 4 Episode I (NPEB00153,
 * EBOOT 01.00).
 *
 * The game already draws on a thread of its own: the main loop runs one fixed
 * 1/60 s step and queues a draw list, the draw thread replays the newest list
 * and swaps. The two meet in one place, the wait at the top of the main loop
 * (00149468). It wakes on the end of a swap or on a 16.67 ms fallback timer,
 * whichever comes first, and discards what arrived in between, so the speed of
 * the game follows the swaps. Here that wait follows a fixed-step clock.
 *
 * It also tells the renderer which textures were loaded (texture_ahead.h).
 *
 * Nothing else changes: every step is the original one, with its own fixed
 * time, and the draw thread is not touched.
 *
 * ultrawide/apply_guest_hooks.py reads the SONIC4_UW_HOOK lines.
 */
#include "ppu_recomp.h"
#include "frame_clock.h"
#include "texture_ahead.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>

typedef void (*guest_fn)(ppu_context*);
#define SONIC4_UW_HOOK(address) \
    extern "C" void sonic4_uw_##address(ppu_context* ctx, guest_fn original)

namespace {

constexpr uint32_t FRAME_INTERVAL = 0x003A7330;  /* float: vblanks per step, 1.0 */
constexpr uint32_t WAIT_QUEUE     = 0x10;        /* event queue id in the wait object */
constexpr uint64_t SYS_TIMER_USLEEP = 0x8D, SYS_EVENT_QUEUE_DRAIN = 0x85;

std::atomic<uint64_t> g_swap_ns{0};
std::atomic<uint32_t> g_swaps{0};

uint64_t now_ns()
{
    return (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

bool env_on(const char* name)
{
    const char* e = getenv(name);
    return e && *e && *e != '0';
}

/* PS3RECOMP_SIM_CLOCK=original keeps the game's own wait, for comparison. */
bool original_clock()
{
    static const bool value = [] {
        const char* e = getenv("PS3RECOMP_SIM_CLOCK");
        const bool original = e && !strcmp(e, "original");
        fprintf(stderr, "[frame-timing] simulation clock: %s, present limit %u fps (0 = unlimited)\n",
                original ? "original (follows swaps)" : "fixed 59.94 Hz", frame_clock_present_fps());
        return original;
    }();
    return value;
}

uint64_t step_ns()
{
    const uint32_t bits = vm_read32(FRAME_INTERVAL);
    float interval;
    memcpy(&interval, &bits, 4);
    if (!(interval >= 1.0f && interval <= 8.0f)) interval = 1.0f;
    return (uint64_t)((double)FRAME_CLOCK_BASE_NS * (double)interval + 0.5);
}

/* Through the guest's own syscall, so the PPU scheduler sees the wait. */
void guest_sleep(ppu_context* ctx, uint64_t ns)
{
    ctx->gpr[11] = SYS_TIMER_USLEEP;
    ctx->gpr[3] = ns / 1000u ? ns / 1000u : 1u;
    lv2_syscall(ctx);
}

/* Once per 600 ticks with PS3RECOMP_FRAME_TIMING=1; dropped time always, at
 * most once a second. */
void report(const frame_clock& c, uint64_t now)
{
    static const bool verbose = env_on("PS3RECOMP_FRAME_TIMING");
    static uint64_t since = now, ticks = 0, dropped = 0, last_drop_log = 0;
    static uint32_t swaps = 0;
    if (c.dropped != dropped && now - last_drop_log >= 1000000000ull) {
        fprintf(stderr, "[frame-timing] too slow to catch up: %llu step(s) skipped (total %llu)\n",
                (unsigned long long)(c.dropped - dropped), (unsigned long long)c.dropped);
        dropped = c.dropped;
        last_drop_log = now;
    }
    if (!verbose || now - since < 5000000000ull) return;
    const double s = (double)(now - since) / 1e9;
    const uint32_t swaps_now = g_swaps.load(std::memory_order_relaxed);
    fprintf(stderr, "[frame-timing] steps/s=%.2f swaps/s=%.2f late=%llu skipped=%llu stalls=%llu\n",
            (double)(c.ticks - ticks) / s, (double)(swaps_now - swaps) / s,
            (unsigned long long)c.late_ticks, (unsigned long long)c.dropped,
            (unsigned long long)c.stalls);
    since = now; ticks = c.ticks; swaps = swaps_now;
}

}  // namespace

/* Main loop: wait for the next step. */
SONIC4_UW_HOOK(00149468)
{
    static frame_clock clock;
    if (original_clock()) {
        original(ctx);
        clock.ticks++;
        report(clock, now_ns());
        return;
    }
    /* The fallback timer keeps posting to this queue; nobody reads it now. The
     * original also hands the queue to the draw thread here, which would post
     * every swap to it: left out, so the draw thread skips that step. */
    ctx->gpr[11] = SYS_EVENT_QUEUE_DRAIN;
    ctx->gpr[3] = vm_read32((uint32_t)ctx->gpr[3] + WAIT_QUEUE);
    lv2_syscall(ctx);

    const uint64_t period = step_ns();
    static uint64_t aligned_to;
    uint64_t now = now_ns();
    uint64_t wait = frame_clock_advance(&clock, now, period);
    const uint64_t swap = g_swap_ns.load(std::memory_order_relaxed);
    if (wait && swap != aligned_to) {
        aligned_to = swap;
        frame_clock_align(&clock, swap, period, frame_clock_present_ns(frame_clock_present_fps()));
        wait = clock.next_ns > now ? clock.next_ns - now : 0;
    }
    if (!wait) guest_sleep(ctx, 0);   /* catching up: still let other threads in */
    while ((now = now_ns()) < clock.next_ns)
        guest_sleep(ctx, clock.next_ns - now);
    report(clock, now);
}

/* Draw thread: end of a frame, the swap has completed. */
SONIC4_UW_HOOK(0013366C)
{
    original(ctx);
    const uint64_t now = now_ns();
    g_swap_ns.store(now, std::memory_order_relaxed);
    frame_clock_swapped(now);
    g_swaps.fetch_add(1, std::memory_order_relaxed);
}

/* Makes a texture from a file of the game: its object, or 0. By the end its bytes are in video
 * memory, and the object holds the registers its draws will set. */
SONIC4_UW_HOOK(0016FC90)
{
    constexpr uint32_t REGISTERS = 0x2C;
    original(ctx);
    const uint32_t object = (uint32_t)ctx->gpr[3];
    if (!object) return;
    texture_ahead t{object + REGISTERS, {}};
    for (uint32_t i = 0; i < TEXTURE_AHEAD_WORDS; i++) t.word[i] = vm_read32(t.regs + i * 4);
    texture_ahead_add(&t);
}
