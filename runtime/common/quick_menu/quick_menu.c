/* quick_menu.c -- see quick_menu.h. */
#include "quick_menu.h"

#define GET(v)    __atomic_load_n(&(v), __ATOMIC_ACQUIRE)
#define SET(v, x) __atomic_store_n(&(v), (x), __ATOMIC_RELEASE)
#define TAKE(v)   __atomic_exchange_n(&(v), 0, __ATOMIC_ACQ_REL)

enum { REPEAT_FIRST = 400, REPEAT_NEXT = 130, PAUSE_AFTER = 250, PAUSE_AGAIN = 1000, PRESS = 120, RUNNING = 200, RESUMING = 3000 };

static int s_item[QM_KINDS], s_count, s_open, s_row, s_toggle, s_tap, s_hold;
/* The thread that reads the controllers. */
static struct {
    unsigned was, steps;
    uint64_t repeat, stepped, try_at, press_until, resume_until;
    int combo, let_go, tries, held, start, paused, resumed;
    unsigned pressing;
} q;

void quick_menu_set(const int* items, int count)
{
    int n = count < QM_KINDS ? count : QM_KINDS;
    for (int i = 0; i < n; i++) SET(s_item[i], items[i]);
    if (GET(s_row) >= n) SET(s_row, 0);
    SET(s_count, n);
}
int quick_menu_count(void) { return GET(s_count); }
int quick_menu_item(int row) { return row >= 0 && row < GET(s_count) ? GET(s_item[row]) : QM_NONE; }
int quick_menu_row(void) { return GET(s_row); }
int quick_menu_is_open(void) { return GET(s_open); }

int quick_menu_toggle(void)
{
    if (!GET(s_count)) return 0;
    SET(s_toggle, 1);
    return 1;
}
void quick_menu_tap(int item) { SET(s_tap, item == QM_NONE ? -1 : item); }
void quick_menu_hold(int on) { SET(s_hold, on); }

/* Start pauses a stage. It goes only to one that is running, never to a paused one, which it
 * would set going; a stage that ignored it (an intro) gets it again. */
static void pause_stage(uint64_t ms) { q.tries = 3; q.try_at = ms + PAUSE_AFTER; }

/* What this menu paused goes on with it. The player's own pause stays. */
static void resume_stage(uint64_t ms) { if (q.paused) { q.resume_until = ms + RESUMING; q.try_at = ms; q.resumed = 0; } }

static void set_open(int on, uint64_t ms)
{
    SET(s_open, on);
    q.let_go = 1;
    q.start = 0;
    if (on) { SET(s_row, 0); q.resume_until = 0; pause_stage(ms); }
}

int quick_menu_update(unsigned buttons, int combo, unsigned steps, uint64_t ms)
{
    const unsigned fresh = buttons & ~q.was, gone = q.was & ~buttons;
    const int toggled = TAKE(s_toggle), tap = TAKE(s_tap), hold = GET(s_hold), count = GET(s_count);
    int chosen = QM_NONE;
    if (steps != q.steps) {
        q.steps = steps; q.stepped = ms;
        if (!GET(s_open) && hold <= 0 && (!q.resume_until || q.resumed)) q.paused = 0, q.resume_until = 0;
    }
    if (hold != q.held) {
        const int was = q.held > 0;
        q.held = hold;
        if (hold > 0) { q.let_go = 1; q.resume_until = 0; pause_stage(ms); }
        else if (was) { q.let_go = 1; if (!hold) resume_stage(ms); }
    }

    if (count && (toggled || (combo && !q.combo))) {
        set_open(!GET(s_open), ms);
        if (!GET(s_open)) resume_stage(ms);
    }
    else if (GET(s_open)) {
        const int row = GET(s_row);
        /* What opened it is let go first. */
        if (q.let_go && !(buttons & ~(unsigned)(QM_UP | QM_DOWN))) q.let_go = 0;
        if (tap) chosen = tap > 0 ? tap : QM_CONTINUE;
        else if (!q.let_go) {
            const int by = !!(buttons & QM_DOWN) - !!(buttons & QM_UP);
            if (by && (fresh & (QM_UP | QM_DOWN) || ms >= q.repeat)) {
                q.repeat = ms + (fresh & (QM_UP | QM_DOWN) ? REPEAT_FIRST : REPEAT_NEXT);
                SET(s_row, (row + by + count) % count);
            }
            if (fresh & QM_CIRCLE) chosen = QM_CONTINUE;
            else if (fresh & QM_CROSS) chosen = quick_menu_item(row);
            /* Start may be the first half of the shortcut: it counts when it is let go. */
            if (fresh & QM_START) q.start = 1;
            else if (gone & QM_START && q.start) { q.start = 0; chosen = quick_menu_item(row); }
        }
        if (chosen) set_open(0, ms);
        if (chosen == QM_CONTINUE || chosen == QM_OVERLAY) resume_stage(ms);
    }
    if (!GET(s_open) && hold <= 0 && !buttons && !combo) q.let_go = 0;
    q.combo = combo;
    q.was = buttons;

    if (q.tries && ms >= q.try_at) {
        if (q.stepped && ms - q.stepped < RUNNING) { q.press_until = ms + PRESS; q.try_at = ms + PAUSE_AGAIN; q.paused = 1; --q.tries; }
        else q.tries = 0;
    }
    if (!GET(s_open) && hold <= 0) q.tries = 0;
    if (q.resume_until && !q.let_go) {
        if (ms >= q.resume_until || buttons) q.resume_until = 0, q.paused = 0;     /* the player took over */
        else if (ms >= q.try_at && ms - q.stepped >= RUNNING) { q.resumed = 1; q.press_until = ms + PRESS; q.try_at = ms + PAUSE_AGAIN; }
    }
    q.pressing = ms < q.press_until ? QM_START : 0;
    return chosen;
}
int quick_menu_blocks(void) { return GET(s_open) || q.held > 0 || q.let_go || q.pressing; }
unsigned quick_menu_pressing(void) { return q.pressing; }
