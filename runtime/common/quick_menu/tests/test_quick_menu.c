/* The quick menu: what opens and closes it, what the game gets meanwhile, and its picture.
 * An argument names a folder for the picture, drawn from the file in SONIC4_QUICK_MENU. */
#undef NDEBUG                   /* the runtimes are built with it */
#include "quick_menu.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static int panel;
int perf_overlay_enabled(void) { return panel; }

static uint64_t ms = 1000;
static unsigned steps;
static int go(unsigned buttons, int combo, int frames)
{
    int chosen = QM_NONE;
    for (int i = 0; i < frames; i++) { const int c = quick_menu_update(buttons, combo, steps, ms += 4); if (c) chosen = c; }
    return chosen;
}

int main(int argc, char** argv)
{
    static const int items[] = { QM_CONTINUE, QM_OVERLAY, QM_LAUNCHER };
    /* Without a menu nothing changes. */
    assert(!quick_menu_toggle() && !go(QM_START, 1, 10) && !quick_menu_is_open() && !quick_menu_blocks());
    go(0, 0, 2);
    quick_menu_set(items, 3);

    /* The shortcut opens it once; held, it neither closes it nor chooses. */
    assert(!go(QM_START | 1, 1, 200) && quick_menu_is_open() && quick_menu_blocks() && !quick_menu_pressing());
    go(0, 0, 2);
    go(QM_DOWN, 0, 1); assert(quick_menu_row() == 1);
    go(QM_DOWN, 0, 90); assert(quick_menu_row() == 1);
    go(QM_DOWN, 0, 20); assert(quick_menu_row() == 2);
    go(0, 0, 1); go(QM_DOWN, 0, 1); assert(quick_menu_row() == 0);
    go(0, 0, 1); go(QM_UP, 0, 1); assert(quick_menu_row() == 2);
    go(0, 0, 1);
    assert(go(QM_CROSS, 0, 1) == QM_LAUNCHER && !quick_menu_is_open());
    /* The button that chose is not the game's until it is let go. */
    assert(quick_menu_blocks()); go(QM_CROSS, 0, 50); assert(quick_menu_blocks()); go(0, 0, 1); assert(!quick_menu_blocks());

    /* Back, the shortcut again, and the key. */
    go(0, 1, 5); go(0, 0, 1); assert(go(QM_CIRCLE, 0, 1) == QM_CONTINUE); go(0, 0, 1);
    go(0, 1, 5); go(0, 0, 1); assert(quick_menu_is_open()); go(0, 1, 5); assert(!quick_menu_is_open()); go(0, 0, 1);
    assert(quick_menu_toggle()); go(0, 0, 1); assert(quick_menu_is_open());
    assert(quick_menu_toggle()); go(0, 0, 1); assert(!quick_menu_is_open() && !quick_menu_blocks());

    /* Start chooses when let go, unless it was the first half of the shortcut. */
    go(0, 1, 5); go(0, 0, 1); go(QM_UP, 0, 1); go(0, 0, 1); assert(quick_menu_row() == 2);
    assert(!go(QM_START, 0, 20)); assert(!go(QM_START | 1, 1, 5) && !quick_menu_is_open()); assert(!go(0, 0, 5));
    go(0, 1, 5); go(0, 0, 1); go(QM_DOWN, 0, 1); go(0, 0, 1); assert(!go(QM_START, 0, 5) && go(0, 0, 1) == QM_OVERLAY); go(0, 0, 1);

    /* A running stage is paused, a still one is left alone, and Start goes once if it worked. */
    int presses = 0, was = 0;
    quick_menu_toggle();
    for (int i = 0; i < 1000; i++) {
        if (!presses || i < 80) steps++;
        go(0, 0, 1);
        const int now = quick_menu_pressing() != 0;
        presses += now && !was; was = now;
    }
    assert(presses == 1);
    quick_menu_tap(QM_OVERLAY); assert(go(0, 0, 1) == QM_OVERLAY && !quick_menu_is_open());
    go(0, 0, 200);

    /* A window of the system's: held still, paused, and let go after it. */
    quick_menu_hold(1);
    presses = was = 0;
    for (int i = 0; i < 200; i++) { if (!presses) steps++; go(0, 0, 1); const int now = quick_menu_pressing() != 0; presses += now && !was; was = now; assert(quick_menu_blocks()); }
    assert(presses == 1);
    quick_menu_hold(0); go(QM_CROSS, 0, 3); assert(quick_menu_blocks()); go(0, 0, 100); assert(!quick_menu_blocks());

    /* Going on takes away the pause this menu made, and only that one. */
    enum { TAP_CONTINUE, KEY, TAP_LAUNCHER, QUICK, HOLD_ON, HOLD_OFF, OWN_PAUSE, WAYS };
    for (int way = 0; way < WAYS; way++) {
        int running = way != OWN_PAUSE, held = 0, n = 0;
        const int window = way == HOLD_ON || way == HOLD_OFF;
        for (int i = 0; i < 100; i++) { steps++; go(0, 0, 1); }
        if (!running) go(0, 0, 100);
        if (window) quick_menu_hold(1); else quick_menu_toggle();
        for (int i = 0; i < 1500; i++) {
            if (i == (way == QUICK ? 80 : 400)) {
                if (window) quick_menu_hold(way == HOLD_ON ? 0 : -1);
                else if (way == KEY) quick_menu_toggle();
                else quick_menu_tap(way == TAP_LAUNCHER ? QM_LAUNCHER : QM_CONTINUE);
            }
            if (running) steps++;
            go(0, 0, 1);
            const int now = quick_menu_pressing() != 0;
            if (now && !held) { running = !running; n++; }
            held = now;
        }
        const int stays = way == TAP_LAUNCHER || way == HOLD_OFF || way == OWN_PAUSE;
        assert(running == !stays && n == (way == OWN_PAUSE ? 0 : stays ? 1 : 2) && !quick_menu_blocks());
        for (int i = 0; i < 100; i++) { steps++; go(0, 0, 1); }
    }

    if (argc > 1) {
        static const int size[][2] = { { 1280, 720 }, { 1920, 1080 }, { 3840, 2160 }, { 640, 480 }, { 320, 180 } };
        quick_menu_picture p, q;
        assert(!quick_menu_draw(1920, 1080, &p));
        assert(quick_menu_escape()); go(0, 0, 2);
        for (int i = 0; i < 5; i++) {
            assert(quick_menu_draw(size[i][0], size[i][1], &p));
            assert(p.x >= 0 && p.y >= 0 && p.x + p.w <= size[i][0] && p.y + p.h <= size[i][1]);
            assert(quick_menu_draw(size[i][0], size[i][1], &q) && q.version == p.version);
            char name[512];
            snprintf(name, sizeof name, "%s/menu-%d.pam", argv[1], size[i][1]);
            FILE* f = fopen(name, "wb");
            fprintf(f, "P7\nWIDTH %d\nHEIGHT %d\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n", p.w, p.h);
            fwrite(p.rgba, 1, (size_t)p.w * (size_t)p.h * 4, f);
            fclose(f);
        }
        const unsigned before = p.version;
        go(QM_DOWN, 0, 1); panel = 1;
        assert(quick_menu_draw(320, 180, &p) && p.version != before);
    }
    puts("quick menu: ok");
    return 0;
}
