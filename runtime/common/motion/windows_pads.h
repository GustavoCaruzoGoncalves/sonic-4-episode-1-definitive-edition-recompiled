/* Windows: the controllers with sensors that XInput never shows (DualShock 4, DualSense,
 * Switch Pro and Joy-Con), read with SDL on a thread of its own. Without them there would be
 * nothing to tilt on a PC. XInput stays as it is and SDL never opens what it serves. */
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

enum { WINDOWS_PADS = 3 };

typedef struct windows_pad {
    uint8_t connected, sticks, rumble;
    uint8_t lx, ly, rx, ry, l2, r2;     /* as cellPad has them: 0..255, centre 128, up is 0 */
    uint16_t buttons;                   /* CELL_PAD_CTRL_* */
    uint16_t vid, pid;
    int type;                           /* SDL_GameControllerType */
} windows_pad;

void windows_pads_read(windows_pad out[WINDOWS_PADS]);      /* the last state; starts the thread */
void windows_pads_play(int which);                          /* the one that plays, or -1: its sensors are used */
void windows_pads_rumble(int which, uint16_t low, uint16_t high);

#ifdef __cplusplus
}
#endif
