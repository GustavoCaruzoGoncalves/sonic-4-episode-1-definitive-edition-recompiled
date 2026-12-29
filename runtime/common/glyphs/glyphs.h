/* Which controller the player is using, and the icons its buttons are shown with.
 *
 * One library for the four runtimes and the launcher:
 *
 *   platform code -> glyph_pad_connected / glyph_input ... what is plugged in and what is being used
 *   glyphs.conf   -> style, touch ........................ what the player asked for
 *                    glyph_current ...................... the icon set, and what each game button is on it
 *   renderer      -> glyph_prompt_match / _draw ......... the game's own button pictures redrawn with it
 *
 * Nothing here reads or changes input: it only watches. docs/CONTROLLER_VISUAL_SYSTEM/. */
#ifndef SONIC4_GLYPHS_H
#define SONIC4_GLYPHS_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Buttons by where they are; what is printed on them is the icon set's business. The order is
 * the one of GLYPHS in scripts/gen_controller_glyphs.py. */
enum {
    GLYPH_SOUTH, GLYPH_EAST, GLYPH_WEST, GLYPH_NORTH,       /* cross circle square triangle */
    GLYPH_L1, GLYPH_R1, GLYPH_L2, GLYPH_R2, GLYPH_L3, GLYPH_R3, GLYPH_START, GLYPH_SELECT,
    GLYPH_DPAD, GLYPH_UP, GLYPH_DOWN, GLYPH_LEFT, GLYPH_RIGHT, GLYPH_LEFTRIGHT,
    GLYPH_STICK, GLYPH_STICK_DOWN, GLYPH_RSTICK, GLYPH_RSTICK_DOWN, GLYPH_SL, GLYPH_SR,
    GLYPH_COUNT, GLYPH_NONE = 0xFF
};

/* Icon sets, in the order of SETS in the same script. */
enum {
    GSET_TOUCH, GSET_SWITCH, GSET_JOYCON, GSET_XBOX360, GSET_XBOXONE, GSET_XBOXSERIES, GSET_XBOX, GSET_PS3, GSET_PS4, GSET_PS5,
    GSET_PLAYSTATION, GSET_GENERIC, GSET_LETTERS, GSET_KEYBOARD, GSET_COUNT
};

/* "Controller Button Style". The names are the ones in glyphs.conf (glyph_style_name). */
enum {
    GSTYLE_AUTO, GSTYLE_SWITCH, GSTYLE_XBOX360, GSTYLE_XBOXONE, GSTYLE_XBOXSERIES, GSTYLE_XBOX, GSTYLE_PS3, GSTYLE_PS4,
    GSTYLE_PS5, GSTYLE_PLAYSTATION, GSTYLE_GENERIC, GSTYLE_LETTERS, GSTYLE_COUNT
};

/* The look of the on-screen buttons. */
enum { GTOUCH_CLASSIC, GTOUCH_NINTENDO, GTOUCH_XBOX, GTOUCH_PLAYSTATION, GTOUCH_GENERIC, GTOUCH_COUNT };

/* Shapes for the two controller pictures. */
enum { GBODY_PS, GBODY_XBOX, GBODY_PRO, GBODY_JOYCON, GBODY_PHONE, GBODY_KEYBOARD, GBODY_COUNT };

/* Where input comes from: controllers 0..GSRC_PADS-1, the touchscreen, the keyboard. */
enum { GSRC_PADS = 8, GSRC_TOUCH = GSRC_PADS, GSRC_KEYBOARD, GSRC_COUNT };

const char* glyph_style_name(int style);
const char* glyph_touch_name(int touch);
int glyph_style_from_name(const char* name);    /* unknown: GSTYLE_AUTO */
int glyph_touch_from_name(const char* name);    /* unknown: GTOUCH_CLASSIC */

/* ---- identification ---- */
/* The icon set of a USB/Bluetooth device. sdl_type is SDL_GameControllerType, 0 when there is
 * none; it only decides what the ids leave open. */
int glyph_set_for_device(uint16_t vid, uint16_t pid, int sdl_type);

/* ---- state ---- */
/* conf: path of glyphs.conf, or NULL to keep the preference in memory. idle_source: what is shown
 * before anything is used and when the last controller is gone, GSRC_TOUCH or GSRC_KEYBOARD. */
void glyph_init(const char* conf, int idle_source);
void glyph_pad_connected(int port, int set, uint64_t now_ms);
void glyph_pad_gone(int port);
/* One look at a source: held is any bit pattern of the buttons that are down, stick is nonzero
 * when a stick is well off its centre. Call it for every source, every poll. */
void glyph_input(int source, uint32_t held, int stick, uint64_t now_ms);
/* Looks at glyphs.conf again when it is time to. Cheap; for the same place as glyph_input. */
void glyph_tick(uint64_t now_ms);
/* glyphs.conf was just written by this program: read it now, whatever its size and time say. */
void glyph_conf_changed(void);
int  glyph_source(void);
/* What is held on the controllers, as glyph_input was told, all ports together; stick: one is off its centre. */
uint32_t glyph_pads_held(int* stick);

void glyph_get_prefs(int* style, int* touch);
void glyph_set_prefs(int style, int touch, int save);

/* What the buttons of the game are on the active controller when they are not where the
 * PlayStation has them (remapped, or a Joy-Con held sideways): up to three to press together,
 * GLYPH_NONE for the rest. NULL is the plain mapping. body: a GBODY_*, or -1 for the set's own.
 * Only controllers are affected. */
typedef uint8_t glyph_map[GLYPH_COUNT][3];
void glyph_set_map(const glyph_map* map, int body);

typedef struct glyph_view {
    int set, body, source, remapped;
    glyph_map map;
} glyph_view;
/* Changes whenever a prompt has to be redrawn; never 0. */
uint32_t glyph_epoch(void);
void glyph_current(glyph_view* out);
/* What it would be for a set, with nothing remapped: for previews. */
void glyph_view_of_set(int set, glyph_view* out);

/* ---- pictures ---- */
enum { GLYPH_CELL = 96 };
/* 96x96 RGBA, straight alpha. 0 when the set has no such button. */
int glyph_icon(int set, int glyph, uint8_t* rgba);

/* The game's pictures of buttons. They are recognised by their content, so the same code works
 * for the original files, the ones older Android versions rewrote and translated ones.
 * px: rows of level 0, RGBA8 or BC3 blocks; sel: which channel of px (0..3 R G B A, 4 one,
 * 5 zero) is seen as A, R, G, B, what the texture's crossbar does. */
int glyph_prompt_size(uint32_t w, uint32_t h);              /* cheap test: could it be one? */
int glyph_prompt_match(const uint8_t* px, uint32_t row_bytes, uint32_t w, uint32_t h, int bc3, const uint8_t sel[4]);  /* 0: no */
/* The picture for the current controller, *ow x *oh RGBA8 in *out (owned by the library until the
 * next call). 0: use the original. One caller at a time (the renderer). */
int glyph_prompt_draw(int prompt, const uint8_t* px, uint32_t row_bytes, uint32_t w, uint32_t h, int bc3, const uint8_t sel[4],
                      const uint8_t** out, uint32_t* ow, uint32_t* oh);
/* L1/R1 on a touchscreen are only offered where the game itself shows them (the leaderboards, the
 * stage select): the renderer says when it uses such a picture, the touch controls ask. Any thread. */
int  glyph_prompt_shoulders(int prompt);                    /* 1: L1 or R1 is on it */
void glyph_shoulders_shown(void);
int  glyph_shoulders_wanted(void);                          /* 1: shown within the last half second */
/* More prompts, written by the localization step: docs/global-localization/CONTRACT.md. */
int glyph_prompts_load(const char* path);

#ifdef __cplusplus
}
#endif
#endif
