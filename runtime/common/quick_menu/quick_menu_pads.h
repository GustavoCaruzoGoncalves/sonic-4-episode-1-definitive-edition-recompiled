/* The menu and the controllers of a PC or an Android device: included by host_pads.h. */
#include "quick_menu.h"

void ps3_host_quit(const char* why);        /* cellSysutil.c */
#ifndef __ANDROID__
#include "perf_overlay.h"
#endif

static void quick_menu_pads(uint64_t now, int combo)
{
    unsigned held = 0;
    for (int i = 0; i < PAD_MAX_HOST_PORTS; i++) {
        const PadHostState* h = &s_host_state[i];
        if (!h->connected) continue;
        held |= h->buttons;
        if (h->analog_ly < 64) held |= CELL_PAD_CTRL_UP;
        if (h->analog_ly > 192) held |= CELL_PAD_CTRL_DOWN;
    }
#ifndef __ANDROID__                         /* there the system's window does all this */
    quick_menu_start();
    combo |= (held & (CELL_PAD_CTRL_START | CELL_PAD_CTRL_SELECT)) == (CELL_PAD_CTRL_START | CELL_PAD_CTRL_SELECT);
#else
    combo = 0;
#endif
    const int chosen = quick_menu_update(held, combo, sonic4_stage_steps, now);
#ifndef __ANDROID__
    if (chosen == QM_OVERLAY) perf_overlay_toggle();
    if (chosen == QM_LAUNCHER) ps3_host_quit("back to the launcher");
#endif
    (void)chosen;
    if (!quick_menu_blocks()) return;
    for (int i = 0; i < PAD_MAX_HOST_PORTS; i++) {
        PadHostState* h = &s_host_state[i];
        if (!h->connected && !(quick_menu_pressing() && h == &s_host_state[pad_host(0)])) continue;
        h->connected = 1;
        h->buttons = 0;
        h->analog_lx = h->analog_ly = h->analog_rx = h->analog_ry = 128;
        h->trigger_l2 = h->trigger_r2 = 0;
        h->press_up = h->press_down = h->press_left = h->press_right = 0;
        h->press_triangle = h->press_circle = h->press_cross = h->press_square = h->press_l1 = h->press_r1 = 0;
    }
    if (quick_menu_pressing()) s_host_state[pad_host(0)].buttons = CELL_PAD_CTRL_START;
}
