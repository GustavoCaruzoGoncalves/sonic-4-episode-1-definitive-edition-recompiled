/* Identification, the active source, the preference and the pictures. See run.sh. */
#include "glyph_pad_map.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int bad;
#define OK(c) do { if (!(c)) { printf("line %d: %s\n", __LINE__, #c); bad = 1; } } while (0)
static int set_now(void) { glyph_view v; glyph_current(&v); return v.set; }
static void tap(int src, uint64_t ms) { glyph_input(src, 1, 0, ms); glyph_input(src, 0, 0, ms + 50); }
static void write_conf(const char* text) { FILE* f = fopen("glyphs.conf", "w"); fputs(text, f); fclose(f); }

static void devices(void)
{
    OK(glyph_set_for_device(0x045E, 0x028E, 0) == GSET_XBOX360);
    OK(glyph_set_for_device(0x045E, 0x02EA, 0) == GSET_XBOXONE);
    OK(glyph_set_for_device(0x045E, 0x0B12, 2) == GSET_XBOXSERIES);
    OK(glyph_set_for_device(0x045E, 0x0B13, 2) == GSET_XBOXSERIES);
    OK(glyph_set_for_device(0x054C, 0x0268, 0) == GSET_PS3);
    OK(glyph_set_for_device(0x054C, 0x05C4, 0) == GSET_PS4);
    OK(glyph_set_for_device(0x054C, 0x0CE6, 0) == GSET_PS5);
    OK(glyph_set_for_device(0x057E, 0x2009, 0) == GSET_SWITCH);
    OK(glyph_set_for_device(0x057E, 0x2006, 0) == GSET_JOYCON && glyph_set_for_device(0x057E, 0x2007, 0) == GSET_JOYCON);
    /* a model that is not in the table: by the maker, then by what SDL found, then nothing */
    OK(glyph_set_for_device(0x045E, 0xFFF1, 0) == GSET_XBOX);
    OK(glyph_set_for_device(0x054C, 0xFFF1, 0) == GSET_PLAYSTATION);
    OK(glyph_set_for_device(0x1234, 0x5678, 0) == GSET_GENERIC);
    OK(glyph_set_for_device(0x1234, 0x5678, 7) == GSET_PS5);
    OK(glyph_set_for_device(0, 0, 0) == GSET_GENERIC);
}

static void sources(void)
{
    glyph_init(NULL, GSRC_TOUCH);                       /* a phone, nothing connected */
    OK(set_now() == GSET_TOUCH);
    uint32_t e = glyph_epoch();
    glyph_pad_connected(0, GSET_XBOX360, 1000);         /* touch -> controller, by connecting it */
    OK(set_now() == GSET_XBOX360 && glyph_epoch() != e);
    tap(GSRC_TOUCH, 1100); OK(set_now() == GSET_XBOX360);      /* too soon after */
    tap(GSRC_TOUCH, 2000); OK(set_now() == GSET_TOUCH);
    tap(0, 3000); OK(set_now() == GSET_XBOX360);
    glyph_pad_connected(1, GSET_PS5, 3500);             /* a second one does not take over by being there */
    OK(set_now() == GSET_XBOX360);
    tap(1, 4000); OK(set_now() == GSET_PS5);
    e = glyph_epoch();                                  /* both at once: no flicker */
    for (uint64_t t = 4100; t < 9000; t += 4) {
        glyph_input(1, t / 200 & 1, 0, t); glyph_input(GSRC_TOUCH, t / 150 & 1, 0, t);
    }
    OK(set_now() == GSET_PS5 && glyph_epoch() == e);
    glyph_input(1, 0, 0, 9000);
    glyph_input(0, 4, 0, 9000);                         /* held down during it: counts once, on the press */
    for (uint64_t t = 9004; t < 12000; t += 4) glyph_input(0, 4, 0, t);
    OK(set_now() == GSET_PS5);
    glyph_pad_gone(1); OK(set_now() == GSET_XBOX360);
    glyph_input(0, 0, 0, 12000);
    glyph_pad_gone(0); OK(set_now() == GSET_TOUCH);
    glyph_pad_connected(0, GSET_SWITCH, 13000); glyph_input(0, 0, 0, 13000); tap(GSRC_TOUCH, 14000);
    glyph_input(0, 0, 1, 15000); OK(set_now() == GSET_SWITCH);     /* a stick is enough */
    /* A stick that drifts keeps the icons for a while, not for good. */
    glyph_input(0, 0, 1, 19000); glyph_input(GSRC_TOUCH, 0, 0, 19000); glyph_input(GSRC_TOUCH, 1u << 14, 0, 19100); OK(set_now() == GSET_SWITCH);
    glyph_input(GSRC_TOUCH, 0, 0, 19200);
    for (int ms = 19200; ms < 21000; ms += 100) glyph_input(0, 0, 1, (uint64_t)ms);
    glyph_input(GSRC_TOUCH, 1u << 14, 0, 21000); OK(set_now() == GSET_TOUCH); glyph_input(GSRC_TOUCH, 0, 0, 21050);
    for (int ms = 21050; ms < 23000; ms += 100) glyph_input(0, 0, 1, (uint64_t)ms);
    OK(set_now() == GSET_TOUCH);
    glyph_input(0, 0, 0, 23000); glyph_input(0, 0, 1, 23100); OK(set_now() == GSET_SWITCH);
    glyph_init(NULL, GSRC_KEYBOARD); OK(set_now() == GSET_KEYBOARD);
}

static void preference(void)
{
    remove("glyphs.conf");
    glyph_init("glyphs.conf", GSRC_TOUCH);
    int style, touch;
    glyph_get_prefs(&style, &touch); OK(style == GSTYLE_AUTO && touch == GTOUCH_CLASSIC);
    glyph_pad_connected(0, GSET_XBOX360, 1000);
    glyph_set_prefs(GSTYLE_PS4, GTOUCH_NINTENDO, 1); OK(set_now() == GSET_PS4);
    tap(GSRC_TOUCH, 3000); OK(set_now() == GSET_SWITCH);
    glyph_init("glyphs.conf", GSRC_TOUCH);              /* started again */
    glyph_get_prefs(&style, &touch); OK(style == GSTYLE_PS4 && touch == GTOUCH_NINTENDO);
    glyph_pad_connected(0, GSET_XBOX360, 1000); OK(set_now() == GSET_PS4);
    glyph_tick(10); write_conf("style=xboxseries\ntouch=classic\n");       /* the launcher, while the game runs */
    glyph_tick(1000); OK(set_now() == GSET_XBOXSERIES);
    /* Same size, and no glyph_tick: what the menu of the game writes must not wait for one. */
    write_conf("style=ps4\ntouch=classic\n"); glyph_conf_changed();
    write_conf("style=ps5\ntouch=generic\n"); glyph_conf_changed();
    glyph_get_prefs(&style, &touch); OK(set_now() == GSET_PS5 && touch == GTOUCH_GENERIC);
    int stick;
    glyph_input(GSRC_TOUCH, 0x4000, 1, 1500); OK(glyph_pads_held(&stick) == 0 && !stick);      /* the screen is no controller */
    glyph_input(0, 0x5, 1, 1600); OK(glyph_pads_held(&stick) == 0x5 && stick);
    glyph_pad_gone(0); OK(glyph_pads_held(NULL) == 0);
    glyph_pad_connected(0, GSET_XBOX360, 1700);
    write_conf("style=nonsense\n\xff\xff"); glyph_tick(2000); OK(set_now() == GSET_XBOX360);
    for (int i = 0; i < GSTYLE_COUNT; i++) OK(glyph_style_from_name(glyph_style_name(i)) == i);
    for (int i = 0; i < GTOUCH_COUNT; i++) OK(glyph_touch_from_name(glyph_touch_name(i)) == i);
    remove("glyphs.conf");
}

static void icons(void)
{
    static uint8_t px[GLYPH_CELL * GLYPH_CELL * 4], other[sizeof px];
    for (int s = 0; s < GSET_COUNT; s++) {
        for (int g = 0; g < GLYPH_SL; g++) {
            const int none = s == GSET_KEYBOARD && (g == GLYPH_L3 || g == GLYPH_R3);
            int seen = 0;
            OK(glyph_icon(s, g, px) == !none);
            for (size_t i = 3; !none && i < sizeof px; i += 4) seen += px[i] > 128;
            if (!none && seen < 300) { printf("set %d glyph %d is almost empty\n", s, g); bad = 1; }
        }
        for (int a = 0; a < 4; a++) for (int b = 0; b < a; b++) {       /* the four faces are four pictures */
            glyph_icon(s, a, px); glyph_icon(s, b, other); OK(memcmp(px, other, sizeof px));
        }
    }
}

static void mapping(void)
{
    pad_config c;
    glyph_map m;
    pad_defaults(&c);
    OK(glyph_map_of_profile(&c.kind[PAD_PRO], PAD_PRO, 1, m) == -1);
    for (int g = 0; g < GLYPH_SL; g++) OK(m[g][0] == g && m[g][1] == GLYPH_NONE);  /* the defaults change nothing */
    pad_preset(&c.kind[PAD_PRO], PAD_PRO, PRESET_LETTERS); glyph_map_of_profile(&c.kind[PAD_PRO], PAD_PRO, 1, m);
    OK(m[GLYPH_SOUTH][0] == GLYPH_EAST && m[GLYPH_EAST][0] == GLYPH_SOUTH);        /* jump is on A, which is on the right */
    c.kind[PAD_PRO].map[ACT_JUMP][0] = PAD_BIT(PAD_L) | PAD_BIT(PAD_ZL); c.kind[PAD_PRO].preset = PRESET_CUSTOM;
    glyph_map_of_profile(&c.kind[PAD_PRO], PAD_PRO, 1, m);
    OK(m[GLYPH_SOUTH][0] == GLYPH_L1 && m[GLYPH_SOUTH][1] == GLYPH_L2 && m[GLYPH_SOUTH][2] == GLYPH_NONE);
    /* on its side: the arrow printed left points down and is the lower button */
    OK(glyph_map_of_profile(&c.kind[PAD_ONLY_LEFT], PAD_ONLY_LEFT, 1, m) == GBODY_JOYCON);
    OK(m[GLYPH_SOUTH][0] == GLYPH_DOWN && m[GLYPH_EAST][0] == GLYPH_RIGHT && m[GLYPH_L1][0] == GLYPH_SL && m[GLYPH_R1][0] == GLYPH_SR);
    OK(m[GLYPH_DPAD][0] == GLYPH_STICK && m[GLYPH_DOWN][0] == GLYPH_STICK_DOWN);
    glyph_map_of_profile(&c.kind[PAD_ONLY_LEFT], PAD_ONLY_LEFT, 0, m); OK(m[GLYPH_SOUTH][0] == GLYPH_SOUTH && m[GLYPH_L1][0] == GLYPH_L1);
    glyph_map_of_profile(&c.kind[PAD_ONLY_RIGHT], PAD_ONLY_RIGHT, 1, m);
    OK(m[GLYPH_SOUTH][0] == GLYPH_EAST && m[GLYPH_EAST][0] == GLYPH_NORTH && m[GLYPH_STICK][0] == GLYPH_RSTICK);
    glyph_map_of_profile(&c.kind[PAD_ONLY_RIGHT], PAD_ONLY_RIGHT, 0, m); OK(m[GLYPH_SOUTH][0] == GLYPH_SOUTH && m[GLYPH_EAST][0] == GLYPH_EAST);
    /* it reaches the picture only while a controller is used */
    glyph_view v;
    glyph_init(NULL, GSRC_TOUCH); glyph_map_of_profile(&c.kind[PAD_ONLY_LEFT], PAD_ONLY_LEFT, 1, m); glyph_set_map(&m, GBODY_JOYCON);
    glyph_current(&v); OK(!v.remapped && v.body == GBODY_PHONE);
    glyph_pad_connected(0, GSET_JOYCON, 1); glyph_current(&v); OK(v.remapped && v.body == GBODY_JOYCON);
    glyph_set_map(NULL, -1);
}

static void pictures(void)
{
    static uint8_t px[32 * 32 * 4];
    const uint8_t argb[4] = { 3, 0, 1, 2 }, swapped[4] = { 3, 2, 1, 0 };
    const uint8_t* out;
    uint32_t w, h;
    for (size_t i = 0; i < sizeof px; i++) px[i] = (uint8_t)(i * 7);
    uint64_t key = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < sizeof px; i += 4)
        key = (key ^ (px[i] | (uint32_t)px[i + 1] << 8 | (uint32_t)px[i + 2] << 16 | (uint32_t)px[i + 3] << 24)) * 0x100000001b3ull;
    OK(!glyph_prompt_match(px, 128, 32, 32, 0, argb));
    FILE* f = fopen("test.glyphs", "w");
    fprintf(f, "%016llx o 32 32 rects south 0 0 32 32\nrubbish\n%016llx o 32 32 rects nothing 0 0 32 32\n", (unsigned long long)key, (unsigned long long)key + 1);
    fclose(f);
    OK(glyph_prompts_load("test.glyphs") == 1); OK(glyph_prompts_load("not there") == 0);
    remove("test.glyphs");
    const int id = glyph_prompt_match(px, 128, 32, 32, 0, argb);
    OK(id > 0); OK(!glyph_prompt_match(px, 128, 32, 32, 0, swapped));
    glyph_init(NULL, GSRC_KEYBOARD); glyph_set_prefs(GSTYLE_XBOX360, 0, 0);
    OK(glyph_prompt_draw(id, px, 128, 32, 32, 0, argb, &out, &w, &h) && w == 96 && h == 96);
    glyph_set_prefs(GSTYLE_PS3, 0, 0);
    OK(!glyph_prompt_draw(id, px, 128, 32, 32, 0, argb, &out, &w, &h));     /* the game's own */
    /* the diagrams, over any bytes, for every set */
    static uint8_t blocks[128 * 128 * 16];
    for (size_t i = 0; i < sizeof blocks; i++) blocks[i] = (uint8_t)(i * 31 >> 3);
    for (int p = 1; p < id; p++) {
        const int s = 1 + p % (GSTYLE_COUNT - 1);
        static const uint32_t size[][2] = { { 512, 512 }, { 256, 256 }, { 512, 256 }, { 32, 32 } };
        glyph_set_prefs(s, 0, 0);
        const uint32_t* z = size[p % 4];
        glyph_prompt_draw(p, blocks, (z[0] + 3) / 4 * 16, z[0], z[1], 1, argb, &out, &w, &h);
    }
}

int main(void)
{
    devices(); sources(); preference(); icons(); mapping(); pictures();
    puts(bad ? "FAILED" : "glyphs: all good");
    return bad;
}
