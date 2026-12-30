/* cc -fsanitize=address,undefined -I.. test_touch.c ../nx_touch.c -lm -lpthread   (tests/run.sh) */
#include "nx_touch.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static int done;
#define OK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); return 1; } ++done; } while (0)
static nx_touch_config c;
static nx_touch_input in;
static nx_touch_sprite list[192];
static nx_touch_output go(unsigned ms) { in.ms += ms; return nx_touch_update(&in); }
static void reset(void) { nx_touch_defaults(&c); memset(&in, 0, sizeof in); in.available = 1; in.ms = 1000; }
static void down(uint32_t id, float x, float y) { in.finger[in.fingers++] = (nx_finger){ id, x, y }; }
static int seen(void) { int n = nx_touch_sprites(list, 192), k = 0; for (int i = 0; i < n; ++i) k += list[i].image != NX_TOUCH_PIECE; return k; }
static int pieces(void) { return nx_touch_sprites(list, 192) - seen(); }
/* The HUD button asks for the quick menu, and that for these options. */
static nx_touch_output tap(float x, float y) { static uint32_t id = 5000; in.fingers = 0; down(++id, x, y); nx_touch_output o = go(16); go(50); in.fingers = 0; go(16); return o; }
static int options(void) { tap(50, 80); OK(nx_touch_wants_menu() && !nx_touch_wants_menu() && pieces() < 8); nx_touch_open(); go(16); return 0; }
int main(void)
{
    const float JX = 0.88f * 1280, JY = 0.72f * 720, DX = 0.14f * 1280, DY = 0.72f * 720;
    nx_touch_label labels[NX_L_ROOM]; for (int i = 0; i < NX_L_ROOM; ++i) labels[i] = (nx_touch_label){ 0, 768, 40, 20 };
    reset(); nx_touch_start(&c); go(16); OK(pieces() == 0); nx_touch_labels(labels); go(16); OK(pieces() == 1);
    reset(); c.haptic = 1; nx_touch_start(&c); go(16);
    OK(seen() == 6);                                                    /* d-pad and five buttons */
    /* Direction and jump together, whichever finger lifts first. */
    down(7, DX + 90, DY); nx_touch_output o = go(16); OK(o.buttons == 0x20 && o.pulse == 40);
    down(9, JX, JY); o = go(16); OK(o.buttons == 0x4020); OK(!go(16).pulse);
    in.finger[0] = in.finger[1]; in.fingers = 1; OK(go(16).buttons == 0x4000);
    in.fingers = 0; OK(go(16).buttons == 0);
    down(1, DX + 80, DY - 80); OK(go(16).buttons == 0x30);               /* diagonal */
    in.finger[0].x = DX + 5; in.finger[0].y = DY; OK(go(16).buttons == 0);      /* dead zone */
    in.finger[0].x = JX; in.finger[0].y = JY; OK(go(16).buttons == 0x20);       /* a finger stays with its control */
    in.fingers = 0; go(16);
    down(1, JX, JY); go(16); in.finger[0].x = 600; OK(go(16).buttons == 0); in.finger[0].x = JX; OK(go(16).buttons == 0x4000);
    down(2, JX + 5, JY); OK(go(16).buttons == 0x4000); in.finger[0] = in.finger[1]; in.fingers = 1; OK(go(16).buttons == 0);
    /* Any controller input hides them at once and releases what a finger held. */
    in.fingers = 0; go(16); down(3, JX, JY); OK(go(16).buttons == 0x4000);
    in.pad_buttons = 0x20; o = go(16); OK(o.buttons == 0 && seen() == 0);
    in.pad_buttons = 0; OK(go(16).buttons == 0 && seen() == 0);          /* the old finger brings nothing back */
    in.fingers = 0; go(16); down(4, JX, JY); o = go(16); OK(o.buttons == 0 && seen() == 6);
    OK(go(16).buttons == 0); in.fingers = 0; go(16); down(5, JX, JY); OK(go(16).buttons == 0x4000);
    in.fingers = 0; in.pad_moved = 1; go(16); OK(seen() == 0); in.pad_moved = 0;
    /* After a time. */
    reset(); c.reappear = NX_TOUCH_ON_TIME; c.reappear_seconds = 2; nx_touch_start(&c); in.pad_buttons = 1 << 14; go(16); OK(seen() == 0);
    in.pad_buttons = 0; go(1900); OK(seen() == 0); down(1, JX, JY); go(16); OK(seen() == 0); go(200); OK(seen() > 0); OK(go(16).buttons == 0);
    /* Only by hand. */
    reset(); c.reappear = NX_TOUCH_MANUAL; nx_touch_start(&c); in.pad_buttons = 1 << 14; go(16); in.pad_buttons = 0; go(99999); down(1, JX, JY); go(16); OK(seen() == 0);
    in.fingers = 0; go(16); in.pad_buttons = 1; go(16); go(700); OK(seen() == 6); in.pad_buttons = 0; go(16); OK(seen() == 6); OK(nx_touch_current()->mode == NX_TOUCH_AUTO);
    /* Always, and not hiding. */
    reset(); c.mode = NX_TOUCH_ALWAYS; nx_touch_start(&c); in.pad_buttons = 1 << 14; go(16); OK(seen() == 6);
    reset(); c.hide_on_pad = 0; nx_touch_start(&c); in.pad_buttons = 1 << 14; go(16); OK(seen() == 6);
    /* Off and on again with the controller alone; off gives no input. */
    reset(); nx_touch_start(&c); go(16); down(1, JX, JY); OK(go(16).buttons == 0x4000);
    in.pad_buttons = 1; go(16); go(500); OK(seen() > 0); o = go(200); OK(o.buttons == 0 && seen() == 0 && nx_touch_changed() && !nx_touch_changed());
    OK(nx_touch_current()->mode == NX_TOUCH_OFF); in.pad_buttons = 0; in.fingers = 0; go(16); down(2, JX, JY); OK(go(16).buttons == 0 && seen() == 0);
    in.fingers = 0; in.pad_buttons = 1; go(16); go(700); in.pad_buttons = 0; go(16); OK(seen() == 6 && nx_touch_current()->mode == NX_TOUCH_AUTO);
    in.pad_buttons = 1; go(16); go(300); in.pad_buttons = 0; go(16); OK(nx_touch_current()->mode == NX_TOUCH_AUTO); OK(seen() == 0);     /* a short press is the game's */
    reset(); c.shortcut = NX_TOUCH_L3R3; nx_touch_start(&c); in.pad_buttons = 2; go(16); go(700); OK(nx_touch_current()->mode == NX_TOUCH_AUTO);
    in.pad_buttons = 6; go(16); go(700); OK(nx_touch_current()->mode == NX_TOUCH_OFF);
    /* Docked, asleep or out of focus. */
    reset(); nx_touch_start(&c); down(1, JX, JY); OK(go(16).buttons == 0x4000); in.available = 0; o = go(16); OK(o.buttons == 0 && o.lx == 128 && seen() == 0);
    in.available = 1; in.fingers = 0; go(16); OK(seen() == 6);
    /* L and R: only while the game shows them, or to arrange them. */
    const float LX = 0.14f * 1280, RX = 0.88f * 1280, SY = 0.34f * 720;
    reset(); nx_touch_start(&c); down(1, LX, SY); OK(go(16).buttons == 0); in.fingers = 0; go(16); const int plain = pieces();
    in.shoulders = 1; go(16); OK(pieces() > plain && seen() == 6); down(2, LX, SY); OK(go(16).buttons == 1 << 10); down(3, RX, SY); OK(go(16).buttons == 3 << 10);
    in.shoulders = 0; OK(go(16).buttons == 0 && pieces() == plain); in.fingers = 0; go(16);
    c.edit = 1; nx_touch_start(&c); go(16); OK(seen() == 14); down(4, RX, SY); go(16); in.finger[0].x -= 128; go(16); OK(nx_touch_current()->control[NX_TOUCH_R1].x < 0.79f);
    /* Stick: fixed and floating. */
    reset(); c.analog = 1; nx_touch_start(&c); go(16); OK(seen() == 7); down(1, DX + 200, DY); o = go(16); OK(o.buttons == 0 && o.lx == 128 && nx_touch_current()->analog);
    in.fingers = 0; go(16); down(2, DX + 100, DY); o = go(16); OK(o.lx == 255 && o.ly == 128); in.finger[0].x = DX - 100; OK(go(16).lx == 1); in.fingers = 0; OK(go(16).lx == 128);
    reset(); c.analog = 1; c.floating = 1; nx_touch_start(&c); down(1, 400, 300); OK(go(16).lx == 128); in.finger[0].y = 200; o = go(16); OK(o.lx == 128 && o.ly == 1);
    /* Arranging: drag, pinch, nothing reaches the game, saved and read back. */
    reset(); nx_touch_start(&c); down(70, 50, 80); o = go(16); OK(!o.buttons); go(300); OK(!nx_touch_current()->edit); go(300); OK(nx_touch_current()->edit); go(900); OK(nx_touch_current()->edit); in.fingers = 0; go(16); OK(nx_touch_current()->edit && pieces() < 40);
    down(1, JX, JY); o = go(16); OK(o.buttons == 0 && o.swallow_pad); in.finger[0].x -= 128; go(16); OK(nx_touch_current()->control[NX_TOUCH_JUMP].x < 0.79f && nx_touch_current()->control[NX_TOUCH_JUMP].x > 0.77f);
    in.finger[0].x -= 0; down(2, JX - 128, JY + 40); go(16); in.finger[1].y += 40; go(16); OK(nx_touch_current()->control[NX_TOUCH_JUMP].scale > 1.9f);
    in.fingers = 0; go(16); OK(nx_touch_changed()); tap(50, 80); OK(!nx_touch_current()->edit && pieces() < 8); OK(!nx_touch_wants_menu()); if (options()) return 1; OK(pieces() > 40);
    /* The options: nothing reaches the game, every control works, a controller button closes them. */
    o = tap(JX, JY); OK(!o.buttons && o.swallow_pad); tap(600, 142); OK(nx_touch_current()->analog); tap(600, 142); OK(!nx_touch_current()->analog);
    down(80, 640, 230); go(16); OK(nx_touch_current()->opacity == 128); in.finger[0].x = 5; go(16); OK(nx_touch_current()->opacity == 0); in.finger[0].x = 1200; go(16); OK(nx_touch_current()->opacity == 255); in.fingers = 0; go(16);
    tap(800, 322); tap(800, 322); tap(640, 378); OK(nx_touch_current()->control[NX_TOUCH_JUMP].opacity == 128 && nx_touch_current()->control[NX_TOUCH_ACTION].opacity == 255);
    for (int i = 0; i < 5; ++i) tap(400, 322);
    tap(364, 378); OK(nx_touch_current()->control[NX_TOUCH_SUPER].opacity == 0);
    tap(900, 442); OK(nx_touch_current()->edit); tap(900, 442); OK(!nx_touch_current()->edit);
    const nx_touch_config kept = *nx_touch_current(); tap(400, 602); OK(nx_touch_current()->opacity == 200 && nx_touch_current()->control[NX_TOUCH_SUPER].opacity == 255); nx_touch_changed();
    tap(800, 602); OK(pieces() < 8); go(16); OK(tap(JX, JY).buttons == 0x4000);
    if (options()) return 1; OK(!nx_touch_wants_pads()); tap(640, 665); OK(nx_touch_wants_pads() && !nx_touch_wants_pads() && pieces() < 8);
    if (options()) return 1; OK(pieces() > 40); in.pad_buttons = 0x4000; o = go(16); OK(o.swallow_pad && pieces() == 0); OK(go(16).swallow_pad); in.pad_buttons = 0; OK(!go(16).swallow_pad); in.pad_buttons = 0x4000; OK(!go(16).swallow_pad); in.pad_buttons = 0;
    tap(200, 200); if (options()) return 1; in.available = 0; go(16); in.available = 1; go(16); OK(pieces() < 8);
    nx_touch_start(&kept);
    char path[] = "/tmp/touchXXXXXX"; OK(mkstemp(path) >= 0); const nx_touch_config now = *nx_touch_current(); OK(nx_touch_save(&now, path));
    nx_touch_config back; OK(nx_touch_load(&back, path)); OK(back.control[NX_TOUCH_JUMP].scale > 1.9f && back.mode == now.mode && back.shortcut == now.shortcut);
    /* Damaged files and values out of range. */
    FILE* f = fopen(path, "w"); fputs("mode=off\nshortcut=none\nopacity=9999\ndead_zone=-4\nreappear=never\njump=1 2\nsuper=nan nan nan 5 1\n=\nx\nstick=floating\n", f); fclose(f);
    OK(nx_touch_load(&back, path) && back.opacity == 255 && back.dead_zone == 0 && back.reappear == 0 && back.shortcut == NX_TOUCH_MINUS && back.floating);
    OK(back.control[NX_TOUCH_JUMP].x > 0.87f && back.control[NX_TOUCH_SUPER].x == 0 && back.control[NX_TOUCH_SUPER].scale == 0.25f);
    remove(path); OK(!nx_touch_load(&back, path) && back.opacity == 200);
    /* Random fingers: never a crash, never a button left behind. */
    reset(); nx_touch_start(&c); srand(1);
    for (int i = 0; i < 200000; ++i) {
        in.fingers = rand() % 11; for (int k = 0; k < in.fingers; ++k) in.finger[k] = (nx_finger){ (uint32_t)(rand() % 12 * 16 + k), (float)(rand() % 1400 - 60), (float)(rand() % 800 - 40) };
        in.pad_buttons = rand() % 5 ? 0 : (unsigned)rand() & 0xFFFF; in.pad_moved = rand() % 40 == 0; in.available = rand() % 30 != 0; go((unsigned)rand() % 90); seen();
        if (i % 1000 == 0) { in.fingers = 0; in.pad_buttons = 0; o = go(16); if (o.buttons || o.lx != 128 || o.ly != 128) { puts("stuck"); return 1; } }
    }
    ++done; printf("%d checks passed\n", done);
    return 0;
}
