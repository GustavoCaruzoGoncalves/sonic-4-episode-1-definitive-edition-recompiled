/* settings_menu.h -- in-game settings that look like Sonic 4's own menus.
 * The simulation stays paused while the menu is open. Live options apply at
 * once; the rest are stored and used the next time the game starts. */
#ifndef SONIC4_SETTINGS_MENU_H
#define SONIC4_SETTINGS_MENU_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const uint8_t* rgba;
    int x, y, w, h;
    unsigned version;
    int out_w, out_h;
} settings_menu_picture;

void settings_menu_start(void);
int  settings_menu_open(void);
int  settings_menu_paused(void);     /* 1 while the simulation must not step */
void settings_menu_toggle(void);
void settings_menu_close(void);

/* Host keys: USB/SDL scancodes on Linux, virtual-key codes on Windows.
 * Returns 1 when the menu took the key. */
int  settings_menu_key(int key, int down);
/* Pad mask in CELL_PAD_CTRL_* bits, sticks 0..255. Call every port-0 read. */
void settings_menu_pad(uint16_t buttons, uint8_t lx, uint8_t ly);
int  settings_menu_eat_pad(void);
/* Touch or mouse, in output pixels. down=1 press, 0 release. */
void settings_menu_pointer(int x, int y, int down);

int  settings_menu_acquire(int width, int height, settings_menu_picture* p);
void settings_menu_release(void);

#ifdef __cplusplus
}
#endif
#endif
