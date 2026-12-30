/* The controller options, over the running game. No console here: nx_input.cpp feeds it and
 * nx_touch_vk.c draws it. What it changes is the pad_config it is given, at once. */
#pragma once
#include "pad_map.h"
#include "nx_draw.h"
#ifdef __cplusplus
extern "C" {
#endif
enum { PAD_VIA_UNKNOWN, PAD_VIA_BLUETOOTH, PAD_VIA_RAIL, PAD_VIA_USB };
typedef struct {
    int id, kind, via, battery;         /* id: the console's place for it; battery 0-4 or -1 */
    int missing;                        /* of a pair or the handheld ones: 1 the left is not there, 2 the right */
    unsigned body[2], keys[2];          /* rgb, left and right */
    pad_raw raw;                        /* as the device says */
} pad_view;
typedef struct {
    const pad_view* pads; int count, active;    /* active: which of them plays, or -1 */
    const nx_finger* finger; int fingers;       /* none when docked */
    int docked; uint64_t ms;
} pad_menu_input;
enum { PAD_MENU_CHANGED = 1, PAD_MENU_CLOSED = 2, PAD_MENU_PULSE = 4 };
void pad_menu_open(void);
void pad_menu_close(void);
int  pad_menu_is_open(void);
int  pad_menu_update(pad_config* c, const pad_menu_input* in);      /* PAD_MENU_* bits */
void pad_menu_notice(const char* text, uint64_t until_ms);          /* a line at the top while the options are closed */
void pad_menu_tick(uint64_t ms);
unsigned pad_menu_keys(const pad_config* c, const pad_view* v);     /* the same fixed buttons as CELL_PAD_CTRL_*: up, down, cross chooses, circle goes back */
int  pad_menu_sprites(nx_touch_sprite* out, int room);              /* any thread */
#ifdef __cplusplus
}
#endif
