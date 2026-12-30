/* quick_menu.h -- the small menu over the running game: go on, a few options, back to the launcher.
 *
 * quick_menu.c is what it does with the buttons, the same everywhere. Who draws it differs:
 *   PC       quick_menu_draw.c, as the performance overlay's picture; texts from the launcher
 *   Switch   runtime/switch/controls/nx_quick_menu.c
 *   Android  a window of the system's (Sonic4Activity.java); here it only holds the game still */
#ifndef SONIC4_QUICK_MENU_H
#define SONIC4_QUICK_MENU_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

enum { QM_NONE, QM_CONTINUE, QM_CONTROLLERS, QM_TOUCH, QM_OVERLAY, QM_LAUNCHER, QM_KINDS };
/* CELL_PAD_CTRL_* */
enum { QM_START = 1 << 3, QM_UP = 1 << 4, QM_DOWN = 1 << 6, QM_CIRCLE = 1 << 13, QM_CROSS = 1 << 14 };

/* What is in it, from the top. Before that it does not open. */
void quick_menu_set(const int* items, int count);
int  quick_menu_count(void);
int  quick_menu_item(int row);
int  quick_menu_row(void);
int  quick_menu_is_open(void);

/* Any thread: a key or a button on the screen. 0 when there is no menu. */
int  quick_menu_toggle(void);
/* Any thread: a finger on a row, or QM_NONE beside the menu. */
void quick_menu_tap(int item);
/* Another window covers the game (1) or no longer does: the game goes on (0), or a stage that
 * this paused stays so (-1). */
void quick_menu_hold(int on);

/* One thread, on every read of the controllers. buttons: everything held, sticks included;
 * combo: the shortcut is held; steps: changes while a stage runs. Returns what was chosen. */
int  quick_menu_update(unsigned buttons, int combo, unsigned steps, uint64_t ms);
/* After it: the game gets no buttons, except these. */
int  quick_menu_blocks(void);
unsigned quick_menu_pressing(void);

/* ---- quick_menu_draw.c ---- */
/* Esc. 0 when the launcher gave no menu: the key is then the backend's own. */
int  quick_menu_escape(void);
/* The menu for an output of this size, premultiplied. 0 when it is closed. Render thread. */
typedef struct { const uint8_t* rgba; int x, y, w, h; unsigned version; } quick_menu_picture;
int  quick_menu_draw(int width, int height, quick_menu_picture* out);
void quick_menu_start(void);

#ifdef __cplusplus
}
#endif
#endif
