/* Touch controls: the Android ones (TouchControlsView and friends), same places, sizes,
 * hit areas and buttons, plus hiding them while a controller is used.
 *
 * Every update gets all fingers that are down, so a finger that vanishes (focus lost,
 * console docked, sleep) releases what it held: there is no "up" event to miss. This file
 * knows nothing of the console; nx_main.cpp feeds it and nx_touch_vk.c draws it. */
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
enum { NX_TOUCH_DPAD, NX_TOUCH_ANALOG, NX_TOUCH_JUMP, NX_TOUCH_ACTION, NX_TOUCH_B, NX_TOUCH_PAUSE, NX_TOUCH_SUPER, NX_TOUCH_L1, NX_TOUCH_R1, NX_TOUCH_CONTROLS,
       NX_TOUCH_TRACK = NX_TOUCH_L1 /* those two are drawn, not pictures */, NX_TOUCH_RING, NX_TOUCH_IMAGES,
       NX_TOUCH_PIECE = NX_TOUCH_IMAGES };                              /* a sprite with its own place in the picture */
enum { NX_TOUCH_AUTO, NX_TOUCH_ALWAYS, NX_TOUCH_OFF };
enum { NX_TOUCH_ON_TOUCH, NX_TOUCH_ON_TIME, NX_TOUCH_MANUAL };
enum { NX_TOUCH_MINUS, NX_TOUCH_L3R3, NX_TOUCH_MINUS_R3, NX_TOUCH_NONE };
typedef struct { float x, y, scale; int opacity, visible; } nx_touch_control;
typedef struct {
    int mode, hide_on_pad, reappear, reappear_seconds, shortcut, analog, floating, dead_zone, opacity, haptic, haptic_strength, edit;
    nx_touch_control control[NX_TOUCH_CONTROLS];
} nx_touch_config;
typedef struct { uint32_t id; float x, y; } nx_finger;              /* 1280x720 */
typedef struct {
    nx_finger finger[16]; int fingers;
    unsigned pad_buttons;       /* CELL_PAD_CTRL_* bits held on a controller */
    int pad_moved;              /* a stick is past its dead zone */
    int available;              /* handheld and in focus */
    int shoulders;              /* the game shows L1/R1: glyph_shoulders_wanted() */
    uint64_t ms;
} nx_touch_input;
typedef struct { unsigned buttons; uint8_t lx, ly; int pulse, swallow_pad; } nx_touch_output;
typedef struct { float x, y, w, h; uint8_t image, r, g, b, a; uint16_t u, v, uw, vh; } nx_touch_sprite;    /* centre and size, 1280x720 */
/* The picture: the images in cells of 256 at the top left, a disc, the HUD button in cells
 * of 128 and the texts around them, and below NX_TOUCH_TEXT_H single letters for the controller options. */
enum { NX_TOUCH_ATLAS_W = 1024, NX_TOUCH_TEXT_H = 1536, NX_TOUCH_ATLAS_H = 2048, NX_TOUCH_ICONS = 768, NX_TOUCH_DISC = 64, NX_TOUCH_HUD = 128 };
enum { NX_HUD_CLASSIC, NX_HUD_DARK, NX_HUD_LIGHT };                    /* looks of the HUD button */
typedef struct { uint16_t u, v, w, h; } nx_touch_label;
enum { NX_L_TITLE, NX_L_LAYOUT, NX_L_DPAD, NX_L_ANALOG, NX_L_JUMP, NX_L_ACTION, NX_L_BACK, NX_L_PAUSE, NX_L_SUPER,     /* the seven names in the order of the controls */
       NX_L_ALL, NX_L_ALL_END, NX_L_ONE, NX_L_ONE_END, NX_L_EDIT, NX_L_HINT, NX_L_RESET, NX_L_DONE, NX_L_TEXTS,
       NX_L_HUD = NX_L_TEXTS, NX_L_HUD_DONE, NX_L_LESS, NX_L_MORE, NX_L_L1, NX_L_R1, NX_L_DIGIT, NX_L_COUNT = NX_L_DIGIT + 10, NX_L_PADS = NX_L_COUNT, NX_L_ROOM };

void nx_touch_defaults(nx_touch_config* c);
int  nx_touch_load(nx_touch_config* c, const char* path);           /* 0: no file, defaults */
int  nx_touch_save(const nx_touch_config* c, const char* path);     /* 1 = saved */
void nx_touch_start(const nx_touch_config* c);
const nx_touch_config* nx_touch_current(void);
nx_touch_output nx_touch_update(const nx_touch_input* in);
int  nx_touch_wants_menu(void);                                     /* 1 once after a tap on the HUD button */
void nx_touch_open(void);                                           /* the options of the touch controls */
int  nx_touch_wants_pads(void);                                     /* 1 once after the player asked for the controller options */
int  nx_touch_changed(void);                                        /* 1 once after the player changed something to save */
void nx_touch_picture(uint8_t* rg, const uint8_t* atlas);             /* the file of make_atlas.py into the picture */
void nx_touch_hud_look(int look);
void nx_touch_labels(const nx_touch_label labels[NX_L_ROOM]);          /* where the texts are in the picture; before that there is no HUD button */
int  nx_touch_sprites(nx_touch_sprite* out, int room);              /* any thread */
#ifdef __cplusplus
}
#endif
