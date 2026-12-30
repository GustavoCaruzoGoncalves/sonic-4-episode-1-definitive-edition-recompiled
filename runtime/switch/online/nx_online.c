/* What the console needs before the online client linked into the game can run: the network, the
 * date and a thread that never goes before the game's own. Called on that thread. */
#include "nx_devlink.h"
#include "online_ranking.h"
#include <switch.h>
#include <stdio.h>
#include <string.h>

void nxl_time_check(int network);                    /* launcher/switch/native/glc_abi.c */

void nx_online_begin(void)
{
    svcSetThreadPriority(CUR_THREAD_HANDLE, 0x3B);
    const int network = nx_dev_sockets();
    nxl_time_check(network);
    fprintf(stderr, "[online] network: %s\n", network ? "open" : "not available");
}

/* The thread that paints the accounts panel. A new thread has one core, the one of the thread that
 * made it; the player waits for this one, so it takes whichever is free. */
void nx_panel_thread(void)
{
    svcSetThreadCoreMask(CUR_THREAD_HANDLE, 2, 7);
}

/* One field. 0: nothing to write, or the player gave up. */
static int keyboard_once(const online_panel_api* panel)
{
    static char name[128], text[600], typed[600];
    const int kind = panel ? panel->panel_field(name, text, sizeof name) : 0;
    SwkbdConfig k;
    if (!kind || R_FAILED(swkbdCreate(&k, 0))) return 0;
    if (kind == 2) swkbdConfigMakePresetPassword(&k); else swkbdConfigMakePresetDefault(&k);
    swkbdConfigSetHeaderText(&k, name);
    swkbdConfigSetGuideText(&k, name);
    swkbdConfigSetInitialText(&k, text);
    swkbdConfigSetStringLenMax(&k, 128);
    memset(typed, 0, sizeof typed);
    const Result rc = swkbdShow(&k, typed, sizeof typed - 1);
    swkbdClose(&k);
    fprintf(stderr, "[accounts] keyboard rc=0x%X\n", rc);
    if (R_FAILED(rc)) { panel->panel_text("\x1b"); return 0; }
    panel->panel_text("\x18");
    panel->panel_text(typed);
    panel->panel_text("\n");
    memset(typed, 0, sizeof typed);
    return 1;
}

/* The console's own keyboard for the fields of the accounts panel, one after the other while the
 * panel goes on to an empty one. The game waits, as it does on the console for any program that
 * asks for a text; it is on the title screen. */
void nx_online_keyboard(void)
{
    while (keyboard_once(online_panel())) {}
}
