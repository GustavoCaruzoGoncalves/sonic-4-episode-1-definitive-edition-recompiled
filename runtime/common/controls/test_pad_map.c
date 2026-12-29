/* cc -Wall -Wextra -DPAD_USUAL_DEAD_ZONE=12 pad_map.c test_pad_map.c && ./a.out */
#include "pad_map.h"
#include <stdio.h>
#include <string.h>
static int bad;
#define OK(c) do { if (!(c)) { printf("line %d: %s\n", __LINE__, #c); bad = 1; } } while (0)
#define B(x) PAD_BIT(PAD_##x)
enum { SELECT = 1, START = 8, UP = 16, L1 = 1 << 10, R1 = 1 << 11, CIRCLE = 1 << 13, CROSS = 1 << 14, SQUARE = 1 << 15 };
static pad_out run(const pad_profile* p, int kind, uint32_t b, int lx, int ly, int rx, int ry)
{
    pad_raw r = { b, { lx, rx }, { ly, ry } };
    pad_out o;
    pad_turn(p, kind, &r);
    pad_apply(p, &r, &o);
    return o;
}
int main(void)
{
    static pad_config c, d;
    const char* path = "pad_map_test.conf";
    pad_out o;
    pad_defaults(&c);
    pad_profile *pro = &c.kind[PAD_PRO], *l = &c.kind[PAD_ONLY_LEFT], *r = &c.kind[PAD_ONLY_RIGHT];
    o = run(pro, PAD_PRO, B(B) | B(UP), 0, 0, 0, 0); OK(o.buttons == (CROSS | UP)); OK(o.lx == 128 && o.ly == 128 && !o.moved);
    o = run(pro, PAD_PRO, 0, 32767, 32767, 0, 0); OK(o.lx == 255 && o.ly == 0 && o.moved);
    o = run(pro, PAD_PRO, 0, -32767, -32767, 0, 0); OK(o.lx == 0 && o.ly == 255);
    o = run(pro, PAD_PRO, 0, 3900, 0, 0, 0); OK(o.lx == 128 && !o.moved);
    /* On its side with the rail up. Pushing to the player's right is down for the left one, up for the right one. */
    o = run(l, PAD_ONLY_LEFT, 0, 0, -32767, 0, 0); OK(o.lx == 255 && o.ly == 128);
    o = run(l, PAD_ONLY_LEFT, 0, 32767, 0, 0, 0); OK(o.ly == 0 && o.lx == 128);
    o = run(r, PAD_ONLY_RIGHT, 0, 0, 0, 0, 32767); OK(o.lx == 255 && o.ly == 128);
    o = run(r, PAD_ONLY_RIGHT, 0, 0, 0, -32767, 0); OK(o.ly == 0 && o.lx == 128);
    o = run(l, PAD_ONLY_LEFT, B(LEFT), 0, 0, 0, 0); OK(o.buttons == CROSS);
    o = run(r, PAD_ONLY_RIGHT, B(A), 0, 0, 0, 0); OK(o.buttons == CROSS);
    o = run(l, PAD_ONLY_LEFT, B(SL) | B(MINUS), 0, 0, 0, 0); OK(o.buttons == (L1 | START) && !o.menu);
    o = run(r, PAD_ONLY_RIGHT, B(SL) | B(SR), 0, 0, 0, 0); OK(o.menu);
    l->vertical = 1; pad_preset(l, PAD_ONLY_LEFT, PRESET_POSITION);
    o = run(l, PAD_ONLY_LEFT, B(DOWN), 0, 32767, 0, 0); OK(o.buttons == CROSS && o.ly == 0);
    /* every default can be pressed, and no two share a button */
    for (int k = 0; k < PAD_KINDS; ++k) for (int v = 0; v < 2; ++v) for (int s = 0; s < 2; ++s) {
        pad_profile p; pad_profile_defaults(&p, k); p.vertical = v; pad_preset(&p, k, s);
        for (int a = 0; a < ACT_COUNT; ++a) for (int t = 0; t < 2; ++t) { OK(!pad_missing(&p, k, a, t)); OK(pad_conflict(&p, a, t) < 0); }
        OK(p.map[ACT_JUMP][0] && p.map[ACT_BACK][0] && p.map[ACT_PAUSE][0] && p.map[ACT_ACTION][0] && p.map[ACT_SUPER][0] && p.map[ACT_MENU][0]);
    }
    /* a combination, and its parts alone */
    pro->preset = PRESET_CUSTOM;
    pro->map[ACT_SELECT][1] = B(L) | B(B);
    o = run(pro, PAD_PRO, B(L) | B(B), 0, 0, 0, 0); OK(o.buttons == SELECT);
    o = run(pro, PAD_PRO, B(B), 0, 0, 0, 0); OK(o.buttons == CROSS);
    pro->map[ACT_ACTION][0] = B(B); OK(pad_conflict(pro, ACT_JUMP, 0) == ACT_ACTION);
    pro->map[ACT_BACK][0] = B(SL); OK(pad_missing(pro, PAD_PRO, ACT_BACK, 0));
    pro->map[ACT_R1][1] = B(RS_UP); o = run(pro, PAD_PRO, 0, 0, 0, 0, 32767); OK(o.buttons == R1);
    pro->invert_y = 1; pro->stick = STICK_RIGHT; pro->sensitivity[1] = 200; pro->dead_zone[1] = 0;
    o = run(pro, PAD_PRO, 0, 0, 0, 0, 8192); OK(o.ly > 188 && o.ly < 196);
    pro->map[ACT_BACK][0] = 0; pro->map[ACT_PAUSE][0] = 0;
    OK(pad_save(&c, path)); OK(pad_load(&d, path)); OK(!memcmp(&c, &d, sizeof c));
    pro->map[ACT_MENU][0] = 0; OK(pad_save(&c, path)); OK(pad_load(&d, path)); OK(d.kind[PAD_PRO].map[ACT_MENU][0] == (B(PLUS) | B(MINUS)));
    FILE* f = fopen(path, "w"); fputs("[pro]\npreset=custom\njump=NOPE+,\nback=A+B+X+Y\nsensitivity=9999 -4\ndead_zone=x\n[bogus]\njump=A\n=\n[", f); fclose(f);
    OK(pad_load(&d, path)); OK(d.kind[PAD_PRO].map[ACT_JUMP][0] == B(B)); OK(d.kind[PAD_PRO].map[ACT_BACK][0] == B(A)); OK(d.kind[PAD_PRO].sensitivity[0] == 200 && d.kind[PAD_PRO].sensitivity[1] == 50);
    remove(path);
    OK(!pad_load(&d, path));
    puts(bad ? "FAILED" : "pad_map: all good");
    return bad;
}
