/* The controller options on the PC: what the player does, and pictures of it (OUT/menu-*.ppm). See run.sh. */
#include "pad_menu.h"
#include "pad_text.h"
#include "nx_touch_text.h"
#include "nx_quick_menu.h"
#include "quick_menu.h"
#include "glyphs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define B(x) PAD_BIT(PAD_##x)
static int bad;
#define OK(c) do { if (!(c)) { printf("line %d: %s\n", __LINE__, #c); bad = 1; } } while (0)
static uint8_t atlas[NX_TOUCH_ATLAS_W * NX_TOUCH_ATLAS_H * 2], screen[1280 * 720 * 3];
static const char* out;
static pad_config c;
static pad_view pads[2];
static pad_menu_input in = { .pads = pads, .count = 1, .ms = 1000 };
static int step(void) { in.ms += 16; return pad_menu_update(&c, &in); }
static int tap(uint32_t b) { pads[in.active].raw.buttons = b; int r = step(); pads[in.active].raw.buttons = 0; return r | step(); }
static int push(int x, int y) { pads[in.active].raw.x[0] = x; pads[in.active].raw.y[0] = y; int r = step(); pads[in.active].raw.x[0] = pads[in.active].raw.y[0] = 0; return r | step(); }
static void picture(const char* name)
{
    static nx_touch_sprite l[1400];
    char path[600];
    const int n = pad_menu_sprites(l, 1400) ?: nx_quick_menu_sprites(l, 1400);
    OK(n < 1400);
    memset(screen, 90, sizeof screen);
    for (int i = 0; i < n; ++i) {
        const nx_touch_sprite* q = &l[i];
        const int x0 = (int)(q->x - q->w / 2), x1 = (int)(q->x + q->w / 2) + 1, y0 = (int)(q->y - q->h / 2), y1 = (int)(q->y + q->h / 2) + 1;
        if (x0 < -1 || x1 > 1282 || y0 < -1 || y1 > 722) { printf("%s: sprite %d outside the screen: %d %d %d %d\n", name, i, x0, y0, x1, y1); bad = 1; }
        for (int y = y0 < 0 ? 0 : y0; y < y1 && y < 720; ++y) for (int x = x0 < 0 ? 0 : x0; x < x1 && x < 1280; ++x) {
            const float a = ((float)x + 0.5f - q->x) / q->w + 0.5f, b = ((float)y + 0.5f - q->y) / q->h + 0.5f;
            if (a < 0 || a >= 1 || b < 0 || b >= 1) continue;
            /* linear, as the console samples it */
            const float fu = q->u + a * q->uw - 0.5f, fv = q->v + b * q->vh - 0.5f;
            const int u = fu < 0 ? 0 : (int)fu, v = fv < 0 ? 0 : (int)fv;
            const float du = fu < 0 ? 0 : fu - (float)u, dv = fv < 0 ? 0 : fv - (float)v;
            const uint8_t* t = atlas + ((size_t)v * NX_TOUCH_ATLAS_W + (size_t)u) * 2;
            const size_t down = v + 1 < NX_TOUCH_ATLAS_H ? NX_TOUCH_ATLAS_W * 2 : 0;
            const float cover = (t[1] * (1 - du) + t[3] * du) * (1 - dv) + (t[1 + down] * (1 - du) + t[3 + down] * du) * dv;
            uint8_t* d = screen + (y * 1280 + x) * 3;
            const int rgb[3] = { q->r, q->g, q->b };
            const float k = cover / 255 * q->a / 255;
            for (int j = 0; j < 3; ++j) d[j] = (uint8_t)(rgb[j] * k + d[j] * (1 - k));
        }
    }
    snprintf(path, sizeof path, "%s/menu-%s.ppm", out, name);
    FILE* f = fopen(path, "wb"); fprintf(f, "P6 1280 720 255\n"); fwrite(screen, sizeof screen, 1, f); fclose(f);
}
static void use(int kind)
{
    pads[0] = (pad_view){ .id = kind == PAD_HANDHELD ? 0x20 : 0, .kind = kind, .via = kind == PAD_HANDHELD ? PAD_VIA_RAIL : PAD_VIA_BLUETOOTH, .battery = 3,
        .body = { kind == PAD_PRO ? 0x2D2D2D : 0x0AB9E6, 0xFF3C28 }, .keys = { 0x323232, 0x323232 } };
    in.active = 0;
    step(); step();
}
/* The quick menu, as nx_input.cpp feeds it. */
static int quick(uint32_t held, int docked, const nx_finger* f)
{
    pads[0].raw.buttons = held; in.ms += 16;
    const int chosen = quick_menu_update(pad_menu_keys(&c, &pads[0]), held == (B(PLUS) | B(MINUS)), 0, in.ms);
    nx_quick_menu(f, f != NULL, docked, 0);
    return chosen;
}
static int touch(float x, float y) { quick(0, 0, &(nx_finger){ 1, x, y }); quick(0, 0, NULL); return quick(0, 0, NULL); }
static void quick_test(void)
{
    const uint32_t both = B(PLUS) | B(MINUS);
    nx_touch_sprite one;
    pad_defaults(&c); use(PAD_PRO); quick(0, 0, NULL);
    quick(both, 0, NULL); OK(quick_menu_is_open()); quick(0, 0, NULL); picture("quick");
    OK(quick_menu_count() == 5); quick(B(DOWN), 0, NULL); quick(0, 0, NULL); OK(quick(B(A), 0, NULL) == QM_CONTROLLERS); quick(0, 0, NULL); OK(!nx_quick_menu_sprites(&one, 1));
    /* on a television there is no touch */
    quick(both, 1, NULL); quick(0, 1, NULL); quick(B(LS_UP), 1, NULL); pads[0].raw.y[0] = 32767; quick(0, 1, NULL); pads[0].raw.y[0] = 0; OK(quick_menu_count() == 4);
    quick(0, 1, NULL); picture("quick-tv"); OK(quick(B(A), 1, NULL) == QM_LAUNCHER); quick(0, 1, NULL);
    /* a left Joy-Con on its side: its lower button chooses */
    use(PAD_ONLY_LEFT); quick(0, 0, NULL); quick_menu_toggle(); quick(0, 0, NULL); quick(0, 0, NULL); OK(quick(B(DOWN), 0, NULL) == QM_CONTINUE); quick(0, 0, NULL);
    use(PAD_HANDHELD); quick(0, 0, NULL);
    /* fingers: the last row, a finger that slides to another row, and one beside the menu */
    quick_menu_toggle(); quick(0, 0, NULL); OK(touch(640, 500) == QM_LAUNCHER);
    quick_menu_toggle(); quick(0, 0, NULL); quick(0, 0, &(nx_finger){ 1, 640, 300 }); quick(0, 0, &(nx_finger){ 1, 640, 500 }); OK(!quick(0, 0, NULL) && !quick(0, 0, NULL) && quick_menu_is_open());
    OK(touch(60, 60) == QM_CONTINUE && !quick_menu_is_open()); quick(0, 0, NULL); OK(!quick_menu_blocks());
}
int main(int argc, char** argv)
{
    static const char* const codes[] = { "en", "pt-BR", "pt_PT", "de", "es", "fr", "it", "ja", "ko", "nl", "pl", "ru", "tr", "uk", "zh-CN", "zh-TW" };
    nx_font fonts[6]; int n = 0;
    out = argv[1];
    for (int i = 2; i < argc && n < 6; ++i) {
        FILE* f = fopen(argv[i], "rb"); if (!f) continue;
        fseek(f, 0, SEEK_END); fonts[n].size = (size_t)ftell(f); rewind(f);
        void* d = malloc(fonts[n].size); if (fread(d, fonts[n].size, 1, f) == 1) fonts[n++].data = d; fclose(f);
    }
    nx_touch_label labels[NX_L_ROOM];
    for (unsigned i = 0; i < sizeof codes / sizeof *codes; ++i) {
        memset(atlas, 0, sizeof atlas);
        OK(nx_touch_text(atlas, labels, codes[i], fonts, n));
        for (int t = 0; t < T_COUNT; ++t) if (!pad_text[t] || !*pad_text[t]) { printf("%s: text %d missing\n", codes[i], t); bad = 1; }
        pad_defaults(&c); pad_menu_open(); use(PAD_PRO);
        char name[40]; snprintf(name, sizeof name, "%s-buttons", codes[i]); picture(name);
        tap(B(R)); snprintf(name, sizeof name, "%s-settings", codes[i]); picture(name);
        tap(B(L)); pad_menu_close();
        quick(0, 0, NULL); quick_menu_toggle(); quick(0, 0, NULL); snprintf(name, sizeof name, "%s-quick", codes[i]); picture(name);
        quick_menu_toggle(); quick(0, 0, NULL); quick(0, 0, NULL);
    }
    memset(atlas, 0, sizeof atlas);
    OK(nx_touch_text(atlas, labels, "pt", fonts, n));
    pad_defaults(&c);

    /* open with the shortcut still held: nothing happens until it is let go */
    pads[0] = (pad_view){ .kind = PAD_PRO, .battery = -1, .raw.buttons = B(PLUS) | B(MINUS) };
    pad_menu_open(); step(); step(); OK(pad_menu_is_open());
    use(PAD_PRO);
    /* give "jump" the button R, then L+ZL as the other way */
    tap(B(A)); step(); OK(tap(B(R)) == PAD_MENU_CHANGED); OK(c.kind[PAD_PRO].map[ACT_JUMP][0] == B(R)); OK(c.kind[PAD_PRO].preset == PRESET_CUSTOM);
    OK(pad_conflict(&c.kind[PAD_PRO], ACT_JUMP, 0) == ACT_R1); step(); picture("conflict");
    tap(B(RIGHT)); tap(B(A)); step();
    pads[0].raw.buttons = B(L); step(); pads[0].raw.buttons = B(L) | B(ZL); step(); picture("capture"); pads[0].raw.buttons = B(ZL); step(); OK(tap(0) == PAD_MENU_CHANGED);
    OK(c.kind[PAD_PRO].map[ACT_JUMP][1] == (B(L) | B(ZL)));
    OK(tap(B(X)) == PAD_MENU_CHANGED); OK(!c.kind[PAD_PRO].map[ACT_JUMP][1]);
    /* too many, opposite, nothing pressed */
    tap(B(A)); step(); OK(!tap(B(A) | B(B) | B(X) | B(Y))); OK(!c.kind[PAD_PRO].map[ACT_JUMP][1]);
    step(); tap(B(A)); step(); OK(!tap(B(LEFT) | B(RIGHT))); OK(!c.kind[PAD_PRO].map[ACT_JUMP][1]);
    step(); tap(B(A)); in.ms += 7000; step(); step(); OK(!tap(B(LEFT)));
    /* the way in cannot be taken away; up from the first row goes to the last */
    tap(B(UP)); OK(!tap(B(X))); OK(c.kind[PAD_PRO].map[ACT_MENU][0]); picture("last");
    tap(B(A)); step(); OK(!tap(B(A))); OK(c.kind[PAD_PRO].map[ACT_MENU][0] == (B(PLUS) | B(MINUS)));
    /* settings */
    step(); tap(B(R)); OK(tap(B(RIGHT)) == PAD_MENU_CHANGED); OK(c.kind[PAD_PRO].preset == PRESET_POSITION); OK(c.kind[PAD_PRO].map[ACT_JUMP][0] == B(B));
    tap(B(RIGHT)); OK(c.kind[PAD_PRO].map[ACT_JUMP][0] == B(A));
    tap(B(DOWN)); tap(B(DOWN)); tap(B(LEFT)); OK(c.kind[PAD_PRO].sensitivity[0] == 95); picture("settings");
    for (int i = 0; i < 30; ++i) tap(B(RIGHT));
    OK(c.kind[PAD_PRO].sensitivity[0] == 200);
    for (int i = 0; i < 6; ++i) tap(B(DOWN));
    OK(tap(B(LEFT)) & PAD_MENU_PULSE); OK(c.kind[PAD_PRO].vibration == 90);
    tap(B(UP)); tap(B(DOWN));
    /* the icons: shared by all controllers, in step with the library */
    { int style, touch;
      for (int i = 0; i < 3; ++i) tap(B(DOWN));
      OK(tap(B(LEFT)) == PAD_MENU_CHANGED); glyph_get_prefs(&style, &touch); OK(style == GSTYLE_LETTERS && touch == GTOUCH_CLASSIC);
      for (int i = 1; i < GSTYLE_COUNT; ++i) { tap(B(RIGHT)); if (i == 1) picture("icons-auto"); if (i == GSTYLE_PLAYSTATION + 1) picture("icons"); }
      tap(B(DOWN)); picture("icons-touch"); tap(B(UP));
      tap(B(RIGHT)); glyph_get_prefs(&style, &touch); OK(style == GSTYLE_LETTERS); tap(B(RIGHT)); glyph_get_prefs(&style, &touch); OK(style == GSTYLE_AUTO);
      tap(B(DOWN)); tap(B(RIGHT)); glyph_get_prefs(&style, &touch); OK(touch == GTOUCH_NINTENDO && style == GSTYLE_AUTO); }
    for (int i = 0; i < 2; ++i) tap(B(DOWN));
    OK(tap(B(A)) == PAD_MENU_CHANGED); OK(c.kind[PAD_PRO].vibration == 100 && c.kind[PAD_PRO].sensitivity[0] == 100); picture("restored");
    /* the test: nothing acts, holding back leaves */
    tap(B(UP)); tap(B(A)); step(); pads[0].raw.buttons = B(A) | B(ZR); pads[0].raw.x[0] = 30000; OK(!step()); picture("test"); pads[0].raw.x[0] = 0; pads[0].raw.buttons = 0; step();
    OK(!tap(B(PLUS))); OK(pad_menu_is_open());
    pads[0].raw.buttons = B(B); for (int i = 0; i < 70; ++i) step(); pads[0].raw.buttons = 0; step(); OK(pad_menu_is_open());
    OK(tap(B(B)) & PAD_MENU_CLOSED); OK(!pad_menu_is_open());
    /* a left Joy-Con on its side: the stick moves the choice, its own buttons work */
    pad_menu_open(); use(PAD_ONLY_LEFT); tap(B(SL)); picture("left");
    push(32767, 0); push(32767, 0);        /* its right is the player's up: from the first row to the one before the last */
    tap(B(DOWN)); step(); OK(tap(B(L)) == PAD_MENU_CHANGED); OK(c.kind[PAD_ONLY_LEFT].map[ACT_R3][0] == B(L));
    /* the second one arrives in the middle of a capture: the pair's settings, nothing half done */
    tap(B(DOWN)); use(PAD_PAIR); OK(pad_menu_is_open()); picture("pair");
    use(PAD_ONLY_RIGHT); picture("right");
    c.kind[PAD_ONLY_LEFT].vertical = 1; pad_preset(&c.kind[PAD_ONLY_LEFT], PAD_ONLY_LEFT, PRESET_POSITION); use(PAD_ONLY_LEFT); picture("left-upright");
    use(PAD_HANDHELD); picture("handheld");
    /* fingers */
    in.fingers = 1; in.finger = &(nx_finger){ 1, 870, 54 }; step(); in.fingers = 0; step(); picture("touch");
    in.fingers = 1; in.finger = &(nx_finger){ 1, 1150, LIST_Y_TEST }; step(); in.fingers = 0; OK(step() == PAD_MENU_CHANGED); OK(c.kind[PAD_HANDHELD].preset == PRESET_LETTERS);
    in.fingers = 1; in.finger = &(nx_finger){ 1, 1210, 54 }; step(); in.fingers = 0; OK(step() & PAD_MENU_CLOSED);
    /* none connected; a list of two */
    pad_menu_open(); in.active = -1; in.count = 0; step(); picture("none");
    use(PAD_PRO); pads[1] = pads[0]; pads[1].kind = PAD_ONLY_RIGHT; pads[0].via = PAD_VIA_USB; in.count = 2; tap(B(L)); picture("devices"); pad_menu_close();
    pad_menu_notice(pad_text[T_LOST], in.ms + 100); pad_menu_tick(in.ms); picture("notice"); pad_menu_tick(in.ms + 200);
    nx_touch_sprite one; OK(!pad_menu_sprites(&one, 1));
    quick_test();
    puts(bad ? "FAILED" : "menu: all good");
    return bad;
}
