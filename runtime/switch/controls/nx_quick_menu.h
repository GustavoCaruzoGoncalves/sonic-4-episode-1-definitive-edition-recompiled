/* The quick menu (runtime/common/quick_menu) on the console: its rows, fingers and picture. */
#pragma once
#include "pad_menu.h"
#ifdef __cplusplus
extern "C" {
#endif
/* After quick_menu_update. finger: none when docked. panel: the performance panel is on. */
void nx_quick_menu(const nx_finger* finger, int fingers, int docked, int panel);
int  nx_quick_menu_sprites(nx_touch_sprite* out, int room);         /* any thread */
#ifdef __cplusplus
}
#endif
